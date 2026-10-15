#include "traffic.h"

#include "corpus.h"
#include "config.h"
#include "netutil.h"
#include "wire.h"

#include <sys/epoll.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// ------------------------------------------------------- server CPU sampling
//
// The only part of this program that looks at the server. Reads utime+stime
// from /proc/<pid>/stat so the traffic phase can say whether the server was
// actually at its limit -- a question self-lag structurally cannot answer,
// because self-lag describes this process.
//
// The comm field is attacker-shaped: it is parenthesised and may itself
// contain spaces and ')' ("(my server)"). Everything before the LAST ')' is
// therefore unparseable by field index, which is why this scans for it rather
// than splitting on whitespace. After that ')' the fields are state(3)..., so
// utime(14) is the 12th token and stime(15) the 13th.
static bool read_proc_cpu(int pid, uint64_t& utime, uint64_t& stime)
{
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    std::FILE* f = std::fopen(path, "r");
    if (!f) return false;

    char buf[4096];
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    if (n == 0) return false;
    buf[n] = '\0';

    const char* close = std::strrchr(buf, ')');
    if (!close) return false;

    const char* p = close + 1;
    unsigned long long vals[13] = {0};
    int got = 0;
    while (got < 13 && *p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        char* endp = nullptr;
        // state(3) is a letter, not a number; strtoull yields 0 for it, which
        // is fine -- only slots 12 and 13 are read.
        vals[got++] = std::strtoull(p, &endp, 10);
        p = (endp == p) ? p + 1 : endp;
    }
    if (got < 13) return false;
    utime = vals[11];   // 12th token after ')'
    stime = vals[12];   // 13th
    return true;
}

// Consumes complete frames from the connection's receive slot and records a
// latency sample for every broadcast-chat frame that carries one of our blobs.
// Frames are parsed in place; at the end only a partial-frame remainder (under
// one frame) is moved to the front of the slot so the next recv() lands
// behind it. Nothing is copied per frame and nothing is allocated.
//
// The server broadcasts "nick: " + blob, so the blob starts after the first
// ": ". Finding it by scan rather than by assuming a fixed nick width keeps
// this working when the client count changes the nick length.
void consume_frames(conn& c, int64_t recv_ts, histogram& lat,
                           uint64_t& frames_in, uint64_t& samples_bad,
                           uint32_t node, uint64_t& foreign)
{
    size_t off = 0;
    const char* in = c.rx;
    while (c.rx_len - off >= k_header_size) {
        uint16_t raw = 0, type = 0;
        std::memcpy(&raw,  in + off, sizeof(raw));
        std::memcpy(&type, in + off + 2, sizeof(type));

        size_t len = 0;
        if (!payload_len(raw, len)) {
            // Malformed under the inclusive convention. Almost always means
            // --proto is set the wrong way round: the stream is then off by
            // four bytes per frame and nothing after this point parses.
            ++samples_bad;
            c.rx_len = 0;
            return;
        }

        if (c.rx_len - off < k_header_size + len)
            break;   // partial frame; wait for more bytes

        const char* payload = in + off + k_header_size;
        off += k_header_size + len;

        // One chat payload -> one delivery sample. Shared by the per-message
        // broadcast frame and the stage C tick frame, which carries many.
        auto sample = [&](const char* p, size_t n) {
            if (n < k_blob_header) { ++samples_bad; return; }
            const char* sep = static_cast<const char*>(std::memchr(p, ':', n));
            if (!sep || (sep + 2) > (p + n)) { ++samples_bad; return; }
            const char*  blob     = sep + 2;           // skip ": "
            const size_t blob_len = static_cast<size_t>((p + n) - blob);
            if (blob_len < k_blob_header) { ++samples_bad; return; }

            // Whose message is this? A room may hold clients from another
            // loadgen process, and subtracting a foreign timestamp means
            // subtracting a foreign clock. Count them so a misconfigured
            // fleet is visible rather than silently folded into the
            // histogram, but never sample them.
            uint32_t origin = 0;
            std::memcpy(&origin, blob + 12, sizeof(origin));
            if (origin != node) { ++foreign; return; }

            int64_t intended = 0;
            std::memcpy(&intended, blob, sizeof(intended));

            // The timestamp is the intended send time, so this subtraction
            // already includes any delay the client itself introduced. That
            // is the point: measuring from the actual send time would delete
            // exactly the samples where something went wrong. See
            // run_traffic(). Under a tick server it also includes the wait
            // for the tick, by design; those rows are not comparable with
            // per-message-broadcast rows.
            lat.add(recv_ts - intended);
        };

        if (type == g_proto.id_tick_out) {
            // Stage C container: the frame itself is not a delivery, each
            // entry is, so frames_in (deliveries) keeps its meaning and the
            // fan-out gate keeps its definition.
            size_t pos = 0;
            while (len - pos >= 2) {
                uint16_t elen = 0;
                std::memcpy(&elen, payload + pos, 2);
                pos += 2;
                if (len - pos < elen) { ++samples_bad; break; }
                ++frames_in;
                sample(payload + pos, elen);
                pos += elen;
            }
            continue;
        }

        ++frames_in;
        if (type != g_proto.id_chat_out || len < k_blob_header)
            continue;
        sample(payload, len);
    }
    if (off) {
        const size_t rem = c.rx_len - off;   // < one frame
        if (rem) std::memmove(c.rx, c.rx + off, rem);
        c.rx_len = static_cast<uint32_t>(rem);
    }
}

// Verdict constants. They also travel in the --dump header so merge.py
// recomputes the fleet-wide verdict from the values this binary actually
// used, rather than tracking them by hand. Rationale for the floor is at
// the verdict itself, bottom of this file.
constexpr int64_t k_lag_floor_ns = 1'000'000;   // 1ms
constexpr int     k_lag_ratio    = 5;

bool dump_stats(const config& cfg, const traffic_stats& st)
{
    std::FILE* f = std::fopen(cfg.dump.c_str(), "w");
    if (!f) return false;
    // Format version plus the verdict constants. merge.py refuses a dump
    // without this line: the alternative is misparsing a stale format, or
    // recomputing the fleet verdict with thresholds this binary never used.
    std::fprintf(f, "netbench-dump v1 lag_floor_ns=%lld lag_ratio=%d\n",
                 static_cast<long long>(k_lag_floor_ns), k_lag_ratio);
    std::fprintf(f, "node %u\n", cfg.node);
    std::fprintf(f, "conns %d\nper_room %d\nrate %.6f\nduration %d\n",
                 cfg.conns, cfg.per_room, cfg.rate, cfg.duration);
    std::fprintf(f, "sent %llu\nframes_in %llu\nbytes_in %llu\n"
                    "unparsed %llu\nforeign %llu\nbackpressed %llu\nlost_conns %d\n",
                 static_cast<unsigned long long>(st.sent),
                 static_cast<unsigned long long>(st.frames_in),
                 static_cast<unsigned long long>(st.bytes_in),
                 static_cast<unsigned long long>(st.samples_bad),
                 static_cast<unsigned long long>(st.foreign),
                 static_cast<unsigned long long>(st.backpressed),
                 st.lost_conns);
    // Additive, and deliberately not a v2. The version guards STRUCTURAL
    // change, where a stale reader misparses; this body is key/value lines
    // and merge.py ignores keys it does not know, so an old merge.py reading
    // a new dump drops this field rather than misreading another one, and a
    // new merge.py reading an old dump simply finds it absent. Neither
    // direction can produce a wrong number, which is the thing v1 protects.
    if (st.server_cpu_pct >= 0.0)
        std::fprintf(f, "server_cpu_pct %.2f\nserver_kern_pct %.2f\n",
                     st.server_cpu_pct, st.server_kern_pct);
    dump_histogram(f, "latency",  st.latency);
    dump_histogram(f, "self_lag", st.self_lag);
    return std::fclose(f) == 0;
}

// Open-loop send scheduling.
//
// Every connection sends at the same rate, so instead of a per-connection
// timer (40k timers is its own performance problem) the schedule is one
// global sequence: message m belongs to connection m % N and is DUE at
// start + m * slot, where slot = 1 / (N * rate). That spreads the load evenly
// across the period instead of firing every connection at once, and it makes
// "am I behind" a single comparison.
//
// The schedule does not depend on replies. Closed-loop sending — wait for the
// echo, then send again — cannot overload the server: when the server slows,
// the client slows with it, the queue never builds, and the latency graph
// comes out flattering and wrong.
void run_traffic(int ep, std::vector<conn>& conns, std::vector<int>& live,
                        const config& cfg, traffic_stats& st)
{
    if (cfg.rate <= 0 || cfg.duration <= 0 || live.empty())
        return;

    // Payload bodies, built once. Nothing is generated per message: RNG in the
    // hot loop is client CPU, and client CPU spent here shows up as server
    // latency in the results.
    //
    // Two sources, and which one is in use changes what the run is for.
    // The filler is a fixed byte count, so frame size is a controlled
    // variable and two runs are comparable. The corpus is realistic chat,
    // with the length distribution real conversations have, so the run
    // exercises every frame-size path at once but its size is no longer a
    // knob. Fixed length stays the default precisely because every recorded
    // baseline used it.
    std::string filler(static_cast<size_t>(std::max(cfg.size, k_size_classes[3])), 'x');
    for (size_t i = 0; i < filler.size(); ++i)
        filler[i] = static_cast<char>('a' + (i % 26));

    corpus body;
    if (cfg.use_corpus) {
        body.build(cfg.corpus_seed, 4096, k_max_blob - k_blob_header);
        std::printf("[cfg ] corpus: %zu lines, %zu..%zu bytes, mean %.1f "
                    "(seed %u)\n",
                    body.size(), body.min_bytes(), body.max_bytes(),
                    body.mean_bytes(), cfg.corpus_seed);
    }

    const size_t  n     = live.size();
    const int64_t slot  = static_cast<int64_t>(1e9 / (static_cast<double>(n) * cfg.rate));
    const int64_t start = now_ns();
    const int64_t end   = start + static_cast<int64_t>(cfg.duration) * 1000000000LL;

    // Server CPU is bracketed over the offered-load window ONLY, never over
    // the drain below: the drain is a second of deliberate near-idle, and
    // folding it in would understate the server by duration/(duration+1).
    uint64_t su0 = 0, ss0 = 0;
    const bool sample_server = cfg.server_pid > 0 &&
                               read_proc_cpu(cfg.server_pid, su0, ss0);
    if (cfg.server_pid > 0 && !sample_server)
        std::fprintf(stderr, "[warn] --server-pid %d is not readable; server "
                             "CPU will not be reported\n", cfg.server_pid);

    // A single tick that falls far behind must not spin forever trying to
    // catch up while never servicing reads. Cap the burst; the resulting
    // lateness is recorded in self_lag rather than hidden.
    const size_t max_burst = std::max<size_t>(1024, n / 8);

    uint64_t m = 0;              // global message index
    size_t   class_cursor = 0;
    // One frame is assembled here and handed to send() directly. Before, the
    // blob was built in one std::string, appended (header + body) into
    // c.pending, sent from there and erased -- three copies of every message
    // and a memmove; now it is one copy into this buffer and one into the
    // kernel. c.pending only ever holds an unsent tail.
    char frame[k_header_size + k_max_blob];

    std::printf("[traf] %zu conns x %.2f msg/s for %ds (slot=%lldns, "
                "target %.0f msg/s)\n",
                n, cfg.rate, cfg.duration, static_cast<long long>(slot),
                static_cast<double>(n) * cfg.rate);

    int64_t next_report = start + 5000000000LL;

    while (!g_stop) {
        const int64_t loop_ts = now_ns();
        if (loop_ts >= end) break;

        // ---- issue everything that is due ----------------------------
        size_t burst = 0;
        for (;;) {
            const int64_t due = start + static_cast<int64_t>(m) * slot;
            if (due > loop_ts || burst >= max_burst) break;

            const int fd = live[m % n];
            conn& c = conns[fd];
            ++m;
            ++burst;
            if (c.state != conn_state::ready) continue;

            // How late this process is issuing the send. This is the number
            // that separates server queueing from client saturation, and
            // without it a saturated client reads as a slow server.
            st.self_lag.add(loop_ts - due);

            // A connection whose pending buffer has not drained is already
            // backpressured; piling on more would measure our own send queue.
            if (c.pending.size() > 64 * 1024) { ++st.backpressed; continue; }

            char* blob = frame + k_header_size;
            std::memcpy(blob,      &due,      sizeof(due));
            std::memcpy(blob + 8,  &c.seq,    sizeof(c.seq));
            std::memcpy(blob + 12, &cfg.node, sizeof(cfg.node));
            std::memcpy(blob + 16, &c.index,  sizeof(c.index));
            size_t blob_len = k_blob_header;
            if (cfg.use_corpus) {
                const std::string& line = body.next();   // built to fit at startup
                std::memcpy(blob + blob_len, line.data(), line.size());
                blob_len += line.size();
            } else {
                const size_t fill = cfg.size_mix
                    ? static_cast<size_t>(k_size_classes[class_cursor++ % 4])
                    : static_cast<size_t>(cfg.size);
                const size_t n = std::min(fill, k_max_blob - k_blob_header);
                std::memcpy(blob + blob_len, filler.data(), n);
                blob_len += n;
            }
            ++c.seq;

            put_header(frame, g_proto.id_chat, blob_len);
            ++st.sent;

            if (!send_frame(fd, c, frame, k_header_size + blob_len)) {
                c.state = conn_state::dead; continue;
            }
            if (!c.pending.empty()) {
                epoll_event ev{};
                ev.events  = EPOLLIN | static_cast<uint32_t>(EPOLLOUT);
                ev.data.fd = fd;
                ::epoll_ctl(ep, EPOLL_CTL_MOD, fd, &ev);
            }
        }

        // ---- service the sockets --------------------------------------
        //
        // The timeout is bounded by when the next message comes due, so the
        // loop neither spins nor oversleeps past a deadline.
        const int64_t next_due = start + static_cast<int64_t>(m) * slot;
        int wait_ms = static_cast<int>((next_due - now_ns()) / 1000000);
        if (wait_ms < 0) wait_ms = 0;
        if (wait_ms > 10) wait_ms = 10;

        epoll_event evs[4096];
        const int ready = ::epoll_wait(ep, evs, 4096, wait_ms);
        if (ready < 0) {
            if (errno == EINTR) continue;
            std::perror("epoll_wait");
            break;
        }

        for (int i = 0; i < ready; ++i) {
            const int fd = evs[i].data.fd;
            conn& c = conns[fd];
            if (c.state != conn_state::ready) continue;

            bool alive = true;
            if (evs[i].events & EPOLLOUT) {
                alive = flush_pending(fd, c);
                if (alive && c.pending.empty()) {
                    epoll_event ev{};
                    ev.events  = EPOLLIN;
                    ev.data.fd = fd;
                    ::epoll_ctl(ep, EPOLL_CTL_MOD, fd, &ev);
                }
            }
            if (alive && (evs[i].events & EPOLLIN)) {
                alive = read_available(fd, c, st.bytes_in);
                // Stamped per socket, not once per epoll batch. Stamping the
                // batch is receive-side coordinated omission — the exact
                // mistake this tool was built to avoid on the send side,
                // wearing the other hat. A saturated client takes longer to
                // walk its ready list, so the frames at the end of the walk
                // are the late ones, and dating them from when the walk began
                // deletes precisely the delay that saturation caused. It is
                // invisible to the self-lag guard, which only watches sends.
                //
                // Measured: at 3M deliveries/s the batch stamp reported p50
                // 0.109ms from one process and 18.868ms from three carrying
                // the same connections and the same load, with the server at
                // 100% CPU and the same user/kernel split in both. The server
                // was doing identical work; only the number of file
                // descriptors per ready list differed, and with it the length
                // of the interval being erased.
                consume_frames(c, now_ns(), st.latency, st.frames_in,
                               st.samples_bad, cfg.node, st.foreign);
            }
            if (!alive || (evs[i].events & (EPOLLERR | EPOLLHUP))) {
                c.state = conn_state::dead;
                ++st.lost_conns;
                ::epoll_ctl(ep, EPOLL_CTL_DEL, fd, nullptr);
                ::close(fd);
            }
        }

        if (now_ns() >= next_report) {
            bool b = false;
            std::printf("[traf] sent=%llu recv=%llu lag_p99=%.3fms lost=%d\n",
                        static_cast<unsigned long long>(st.sent),
                        static_cast<unsigned long long>(st.frames_in),
                        static_cast<double>(st.self_lag.pct(0.99, b)) / 1e6,
                        st.lost_conns);
            next_report = now_ns() + 5000000000LL;
        }
    }

    // ---- server CPU over the offered-load window -----------------------
    if (sample_server) {
        uint64_t su1 = 0, ss1 = 0;
        const int64_t cpu_end = now_ns();
        if (read_proc_cpu(cfg.server_pid, su1, ss1)) {
            const double ticks = static_cast<double>((su1 - su0) + (ss1 - ss0));
            const double wall  = static_cast<double>(cpu_end - start) / 1e9;
            const double hz    = static_cast<double>(::sysconf(_SC_CLK_TCK));
            if (wall > 0 && hz > 0) {
                st.server_cpu_pct  = 100.0 * (ticks / hz) / wall;
                st.server_kern_pct = ticks > 0
                    ? 100.0 * static_cast<double>(ss1 - ss0) / ticks
                    : 0.0;
            }
        }
    }

    // ---- drain tail ---------------------------------------------------
    //
    // Messages in flight when the clock ran out are still real deliveries.
    // Stopping dead would truncate the slowest samples, which is the same
    // mistake as coordinated omission wearing a different hat.
    const int64_t drain_until = now_ns() + 1000000000LL;
    while (!g_stop && now_ns() < drain_until) {
        epoll_event evs[4096];
        const int ready = ::epoll_wait(ep, evs, 4096, 100);
        if (ready <= 0) { if (ready < 0 && errno == EINTR) continue; else if (ready == 0) continue; else break; }
        for (int i = 0; i < ready; ++i) {
            const int fd = evs[i].data.fd;
            conn& c = conns[fd];
            if (c.state != conn_state::ready) continue;
            if (evs[i].events & EPOLLIN) {
                if (!read_available(fd, c, st.bytes_in)) {
                    c.state = conn_state::dead;
                    ++st.lost_conns;
                    ::epoll_ctl(ep, EPOLL_CTL_DEL, fd, nullptr);
                    ::close(fd);
                    continue;
                }
                // Per socket, for the reason given in the main loop. The drain
                // phase exists to catch the slowest samples, so batch-stamping
                // here would truncate exactly what it was added to preserve.
                consume_frames(c, now_ns(), st.latency, st.frames_in,
                               st.samples_bad, cfg.node, st.foreign);
            }
        }
    }
}

// The end-of-run report. Kept beside run_traffic rather than in main because
// every number it prints is a field of traffic_stats, and the verdict rules are
// part of what the traffic phase means, not part of process startup.
bool report(const config& cfg, const traffic_stats& st)
{
    if (cfg.rate <= 0 || cfg.duration <= 0) return true;

    std::printf("\n[stat] node=%u sent=%llu frames_in=%llu bytes_in=%llu "
                "unparsed=%llu foreign=%llu backpressed=%llu lost_conns=%d\n",
                cfg.node,
                static_cast<unsigned long long>(st.sent),
                static_cast<unsigned long long>(st.frames_in),
                static_cast<unsigned long long>(st.bytes_in),
                static_cast<unsigned long long>(st.samples_bad),
                static_cast<unsigned long long>(st.foreign),
                static_cast<unsigned long long>(st.backpressed),
                st.lost_conns);
    print_histogram("delivery latency", st.latency);
    print_histogram("client self-lag",  st.self_lag);

    // The server side, when --server-pid was given. Everything else printed
    // here describes this process; a run can be perfectly clean by every
    // client-side measure and still be nowhere near the server's ceiling.
    // Stated as a share of ONE core because that is what was sampled -- for a
    // threaded server saturation is some multiple of it.
    //
    // Deliberately makes no claim when the reading is HIGH. 100% of a core is
    // not saturation for this server (it held 100% across a 3.3x throughput
    // range while batching amortised syscalls), so the only sound inference
    // is the negative one below.
    if (st.server_cpu_pct >= 0.0) {
        std::printf("[srv ] server CPU %.0f%% of one core "
                    "(user %.0f%% / kernel %.0f%%) over the traffic window\n",
                    st.server_cpu_pct,
                    100.0 - st.server_kern_pct, st.server_kern_pct);
        if (st.server_cpu_pct < 95.0)
            std::printf("[srv ] the server was NOT CPU-bound on one core; if "
                        "it is single-threaded this run is below its ceiling "
                        "and the latency above is a below-knee number\n");
    }

    // Two independent fleet checks, because they catch different mistakes
    // and neither one subsumes the other.
    //
    // Measured fan-out is the one that matters. Every chat sent should come
    // back once per room member, so frames_in/sent recovers the room size
    // the server actually used. Run two processes with the same --node and
    // their rooms merge: 2000 clients at --per-room 10 measured 2.01, not
    // 10, and the offered load was double what the command line asked for.
    // This catches the duplicate-node case that the ownership stamp cannot,
    // since two processes claiming node 0 are indistinguishable by
    // construction.
    bool   fanout_bad = false;
    double fanout     = 0.0;
    if (st.sent) {
        fanout = static_cast<double>(st.frames_in) /
                 static_cast<double>(st.sent);
        const double want = static_cast<double>(cfg.per_room);
        std::printf("[fleet] measured fan-out %.2f (--per-room %d)\n",
                    fanout, cfg.per_room);
        fanout_bad = fanout > want * 1.05 || fanout < want * 0.95;
    }

    // The ownership stamp catches the other direction: distinct node ids
    // whose clients nevertheless ended up in one room. Rooms are namespaced
    // by node, so under the current design this cannot happen and the
    // counter is an assertion on that invariant — it will start earning its
    // keep the moment a cross-node fan-out knob exists.
    if (st.foreign)
        std::printf("[fleet] %llu chat frames were stamped by a different "
                    "node and were excluded from the histogram. Rooms are "
                    "supposed to be node-private; they are not.\n",
                    static_cast<unsigned long long>(st.foreign));

    if (!cfg.dump.empty() && !dump_stats(cfg, st))
        std::fprintf(stderr, "could not write --dump %s\n", cfg.dump.c_str());

    // The verdict. Latency numbers taken while this process was itself
    // falling behind describe this process, not the server, and reporting
    // them without saying so is the classic way to publish a wrong result.
    //
    // The ratio alone is not enough. Self-lag inflates measured latency
    // roughly additively, so what decides whether a run is usable is
    // whether subtracting it would change the conclusion. Near the knee
    // both numbers shrink to the same scale and the bare ratio starts
    // flipping on scheduler noise: three back-to-back runs at the same
    // rate reported self-lag 0.133/0.143/0.131ms against latency
    // 0.726/0.658/0.604ms — indistinguishable measurements, and the
    // 5x ratio called the first OK and the other two VOID. Hence the
    // absolute floor: below a millisecond of client jitter, a server
    // whose p99 is sub-millisecond is sub-millisecond either way, and
    // the honest report is the corrected lower bound, not a thrown-away
    // run. Above the floor the correction is load-bearing and the run
    // really does describe the client.
    bool lat_beyond = false, lag_beyond = false;
    const int64_t lat99 = st.latency.pct(0.99, lat_beyond);
    const int64_t lag99 = st.self_lag.pct(0.99, lag_beyond);

    // Fan-out is checked BEFORE self-lag, and it voids the run outright.
    //
    // It used to be an advisory line, and an advisory line is not a gate:
    // orphaned loadgen processes left over from a killed run stayed in the
    // rooms, drove measured fan-out to 17.4 against --per-room 10, and the
    // run reported HIGHER throughput as a result. Contamination that reads
    // as a better result is the kind a human confirms rather than questions,
    // so it has to fail loudly or it does not fail at all.
    //
    // It comes first because it is the more fundamental failure: self-lag
    // asks whether this process kept up with the load it offered, which is
    // not a meaningful question once the offered load is not the one the
    // command line asked for.
    // High and low mean opposite things and need opposite advice. ABOVE
    // --per-room, rooms hold more clients than asked: contamination, and it
    // shows up as HIGHER throughput, which is the kind of wrong number a
    // human confirms rather than questions. BELOW, the messages were sent but
    // the deliveries never came back inside the run: overload somewhere, and
    // self-lag says which side.
    if (fanout_bad) {
        if (fanout > cfg.per_room)
            std::printf("[VOID] measured fan-out %.2f exceeds --per-room %d — "
                        "rooms hold more clients than requested, so the "
                        "offered load is larger than the command line asked "
                        "for and the throughput above is inflated. Usual "
                        "causes: two processes sharing a --node, or orphaned "
                        "loadgen processes still holding connections "
                        "(check: pgrep -x loadgen).\n",
                        fanout, cfg.per_room);
        else
            std::printf("[VOID] measured fan-out %.2f is below --per-room %d — "
                        "deliveries that were sent never arrived, so the "
                        "histogram is missing exactly its slowest samples. "
                        "Something was overloaded: read self-lag above to see "
                        "which side, and lower --rate or --conns.\n",
                        fanout, cfg.per_room);
        return false;
    }

    // Connection loss is checked next, for the same reason fan-out is checked
    // at all: a connection that dies mid-run stops offering load, so the load
    // actually offered is neither the requested one nor even a constant.
    //
    // This was an advisory line until 2026-09-01, and the 2026-08-30 lesson
    // repeated itself exactly: a run that lost 1,984 of 10,008 connections and
    // delivered 81% of what was offered printed lost_conns=1984 and then
    // "[ OK ] ... no node was the bottleneck". True as written — the client was
    // fine — and read as an endorsement of a number that describes a server
    // shedding a fifth of its clients. Printing a fact nothing acts on is how
    // the fan-out defect survived two sweeps.
    //
    // The usual cause is the server: server-epoll closes a connection whose
    // send buffer passes k_send_cap (256 KiB), which is its slow-reader
    // defence doing its job under a load it cannot serve. Every clean rung of
    // both payload ladders measured exactly zero, so the band below is
    // margin, not tuning.
    if (cfg.conns > 0 && st.lost_conns >
                             static_cast<int>(0.005 * cfg.conns)) {
        std::printf("[VOID] %d of %d connections died during the run (%.1f%%) "
                    "— the offered load fell while it was being measured, so "
                    "the throughput above is an average over a load nobody "
                    "chose. Check the server for connection closes (for "
                    "server-epoll: \"send buffer over cap\"); if the server is "
                    "shedding, this rate is past its ceiling.\n",
                    st.lost_conns, cfg.conns,
                    100.0 * st.lost_conns / cfg.conns);
        return false;
    }

    // A censored latency p99 is checked before the ratio, because the ratio
    // cannot be evaluated against it. pct() returns the 1s range limit when
    // the p99 falls inside the overflow count, so lat99 is then a floor and
    // `lag99 * 5 > lat99` compares self-lag against the instrument's ceiling
    // instead of against a measurement: any self-lag under 200ms passes. The
    // 2026-09-02 12M sds row (16 nodes, § 4) did exactly that: self-lag p99
    // 3.83ms, zero closes, latency p99 censored at 1s, "[ OK ] ... the client
    // was not the bottleneck". True as written, and read as a lossless rung. It was not one: deliveries that
    // queue for seconds describe a server past its ceiling in a run too short
    // to show the shed, and a p99 the histogram cannot express is not a
    // number the pair rule can compare. Same reasoning as connection loss
    // above — a fact nothing acts on is not a gate — so it voids.
    if (st.latency.total == 0) {
        std::printf("[VOID] no latency samples\n");
        return false;
    } else if (lat_beyond) {
        std::printf("[VOID] latency p99 is past the 1s histogram range "
                    "(self-lag p99 %.3fms) — the self-lag ratio would be "
                    "tested against the instrument's ceiling, not a "
                    "measurement, so it has not been applied. Deliveries "
                    "queued for seconds%s; a rung whose p99 is off the "
                    "scale is past the server's ceiling whether or not it "
                    "closed anything. Lower --rate.\n",
                    static_cast<double>(lag99) / 1e6,
                    // lat99 is the range limit here, so this is the ratio
                    // test against the ceiling: failing even that means the
                    // client was late in its own right.
                    lag99 * k_lag_ratio > lat99
                        ? " (and this process was itself late; read self-lag above)"
                        : " and not on this side");
        return false;
    } else if (lag99 * k_lag_ratio > lat99 && lag99 >= k_lag_floor_ns) {
        std::printf("[VOID] self-lag p99 (%.3fms) is not small against "
                    "latency p99 (%.3fms) — this run measured the client, "
                    "not the server. Lower --rate or --conns, or add "
                    "processes and machines.\n",
                    static_cast<double>(lag99) / 1e6,
                    static_cast<double>(lat99) / 1e6);
        return false;
    } else if (lag99 * k_lag_ratio > lat99) {
        std::printf("[WARN] self-lag p99 (%.3fms) is a large fraction of "
                    "latency p99 (%.3fms), but is under 1ms in absolute "
                    "terms. Read the server p99 as >= %.3fms; the run is "
                    "usable, the headroom is not.\n",
                    static_cast<double>(lag99) / 1e6,
                    static_cast<double>(lat99) / 1e6,
                    static_cast<double>(lat99 - lag99) / 1e6);
    } else {
        std::printf("[ OK ] self-lag p99 (%.3fms) is small against latency "
                    "p99 (%.3fms); the client was not the bottleneck\n",
                    static_cast<double>(lag99) / 1e6,
                    static_cast<double>(lat99) / 1e6);
    }
    return true;
}
