# server-epoll

Single-threaded, level-triggered epoll chat server. It began as a throwaway
build whose job was to teach the readiness model and get the protocol logic
right somewhere cheap to debug, before the port to io_uring in `server-uring`.

**It is no longer throwaway: it is the control group.** Every claim the
io_uring engine makes is a comparison against the numbers this server
produces, and a comparison is only worth as much as its baseline. That is a
permanent job, so this code stays.

The control for the io_uring server is `server-epoll` with `CHAT_FLUSH=batch
CHAT_TICK_HZ=30 CHAT_TICK_MODE=coalesce`, the stage C shape measured in
[result-notes/2026-09-03-the-tick-budget-stage-c.md](../result-notes/2026-09-03-the-tick-budget-stage-c.md).
Its home is [`result-notes/README.md`](../result-notes/README.md) § The control.

The measured server is two files: `server.cpp`, the event loop and the chat
logic on the STL, and `tick_logic.h`, the tick-budget experiment's logic term
and instrument, which uses no STL so it can be shared unchanged with the
io_uring server. `server_sds.cpp` is a third file and a separate binary, the
`sds::` control described below. Unit docs:
[`doc/server.md`](doc/server.md), [`doc/tick_logic.md`](doc/tick_logic.md),
[`doc/server_sds.md`](doc/server_sds.md).

Deliberately uses the STL and no abstractions. None of the
`engine-uring` rules (no-STL, `sds::` containers, `u08` aliases) apply here,
and they should not — a control group written under the engine's constraints
would be measuring the constraints. **Do not make this fancy.** Change it only
to fix a defect or to keep it a fair opponent, never to make it faster in a way
the engine does not also get.

The one exception is a **second build**, [`server_sds.cpp`](server_sds.cpp):
the same server with its containers swapped for the engine's `sds::`
primitives, consumed through the same `find_package` seam the io_uring server
uses. It exists so the STL-versus-`sds::` delta is a measured row and so the
epoll control and the io_uring server share their data structures and differ
only in the I/O mechanism. `server.cpp` itself is unchanged; see
[`doc/server_sds.md`](doc/server_sds.md) for what the second build is and
[`result-notes/2026-09-02-stl-to-sds-the-measured-delta.md`](../result-notes/2026-09-02-stl-to-sds-the-measured-delta.md)
for what it measured.

## Build and run

```bash
make                 # the build you MEASURE with (-O2 -DNDEBUG)
./server 9000

make asan            # server-asan: correctness only, roughly half the throughput
```

### Two builds

| binary | source | containers | needs |
|---|---|---|---|
| `server` | `server.cpp` | STL | `make` only — the published baseline, dependency-free on purpose |
| `server-sds` | `server_sds.cpp` | `sds::ring_buffer`, `sds::cstr_hash_map`, `sds::malloc_vector`, an `mmap` slab | cmake and an **installed** engine prefix |

```bash
# once: install the engine, exactly as CI and server-uring do
cmake -S ../engine-uring -B ../build/engine -DCMAKE_BUILD_TYPE=Release
cmake --build ../build/engine && cmake --install ../build/engine --prefix ../build/prefix

make sds             # server-sds, -O2 -DNDEBUG, via CMakeLists.txt + find_package(iouring_net)
make sds-asan        # server-sds-asan: correctness only
IOURING_NET_PREFIX=/elsewhere make sds     # if the prefix lives elsewhere
```

The two binaries do not read the same environment. Both read `CHAT_FLUSH`,
`CHAT_MAX_CONNS`, `CHAT_QUIET` and `CHAT_SNDBUF`. Only `server` reads the
tick knobs (`CHAT_TICK_HZ`, `CHAT_TICK_MODE`, `LOGIC_NS_PER_ENTITY_TICK`,
`LOGIC_NS_PER_MSG`, `LOGIC_BYTES_PER_ENTITY`, `CHAT_TICK_DUMP`) and sends
the type-102 `S_TICK` frame; `server_sds.cpp` does not include
`tick_logic.h`. Only `server-sds` reads `CHAT_SHORT_READ=1`. So `server-sds`
can be compared with `server` only on untimed rows (no `CHAT_TICK_HZ`), as
the STL-to-sds note does; it cannot run the control above. It says
`(sds)` in its banner, and `--server-pid` needs the exact process name
(`pgrep -x server-sds`).

## Test modes

The clients live in [`client-bench`](../client-bench) — both of them, because
an instrument that lives inside one of the two things it compares makes the
comparison harder to justify than it should be.

```bash
cd ../client-bench
python3 chatcli.py interactive --nick alice --room lobby
python3 chatcli.py verify  --clients 8  --messages 20    # content correctness
python3 chatcli.py dribble                               # one byte per send
python3 chatcli.py load    --clients 30 --messages 30
CHAT_SNDBUF=8192 ./server 9000                           # then:
python3 chatcli.py slowreader --clients 8 --messages 300
```

`CHAT_SNDBUF` exists because of a real trap — see lesson 7.

### Verified results

| test | result |
|---|---|
| `dribble` | server reassembles frames split across many `recv()` calls |
| `verify` 8×20 | 1,280/1,280 deliveries, exact bodies, 0 missing / 0 duplicate / 0 misattributed |
| `load` 30×30 | 900 chats → 27,495 frames, 100% delivery, ASan clean |
| `slowreader` | `[drop] fd=7 send buffer over cap (261948 B)`, server stays responsive. With today's `chatcli.py` the flooding clients do not read during the flood either, so all 8 are dropped, on both builds |
| SIGINT | clean shutdown via `signalfd` |
| `loadgen` | see [`result-notes/`](../result-notes/) — byte-bound ceiling ≈1.78 GB/s with `CHAT_FLUSH=batch`; the earlier 2M deliveries/s figure was the client's limit, not the server's |

## Clients live in `client-bench`

Both the load generator (`src/`, driven by `fleet.py`) and the interactive/verify
client (`chatcli.py`) were extracted to [`client-bench`](../client-bench). They had to
leave: this server is the control group and stays, but both clients are shared
with the io_uring server it is compared against, and an instrument that lives
inside one of the two things it measures is not an instrument.

```bash
cd ../client-bench && make
CHAT_FLUSH=batch CHAT_MAX_CONNS=60000 CHAT_QUIET=1 ./server 9000     # here
python3 fleet.py --nodes 3 --conns 3334 --rate 20 --duration 20 --port 9000
```

Use `fleet.py`, not a single `./loadgen`, for anything above ~500k
deliveries/s. One client process reports plausible numbers while saturated —
see § "One process cannot verify itself" in
[`result-notes/2026-08-17-epoll-baseline-fleet.md`](../result-notes/2026-08-17-epoll-baseline-fleet.md).

Three environment knobs exist for it:

- `CHAT_FLUSH=batch` defers sends to one flush pass at the end of the epoll
  batch instead of calling `send()` inline per recipient. **See lesson 8 — at
  the same offered load it is worth four orders of magnitude on the p50 while
  moving the same number of frames, and it is the only fair baseline to
  compare io_uring against.** Any value other than `batch`, including a
  typo, means `immediate`; the `[cfg ] send flush = …` banner line says
  which one ran.
- `CHAT_MAX_CONNS` raises the connection cap from its 4096 default. The server
  also raises its own `RLIMIT_NOFILE` to match — without that the cap just
  trades a polite refusal for lesson 6's EMFILE livelock nine thousand
  connections early.
- `CHAT_QUIET=1` suppresses the per-accept log line. Above a few thousand
  connections that line is a syscall per accept on line-buffered stdout, and
  it makes the server look slow when the measurement is really measuring
  `printf`.

### The tick-budget experiment (`CHAT_TICK_HZ`)

`tick_logic.h` gives the server a synthetic game tick and the instrument that
measures it. Unset, every hook is a no-op and the loop is the one that
produced every row in `result-notes/`. Set, `epoll_wait` becomes
`epoll_pwait2` bounded by the next deadline, and at each deadline the tick
walks every live session's state block and spins the configured logic cost.
Chat semantics are unchanged: the tick is *added* work on a timer, so the
load generator and its verdict still gate the row. The design is
[`design-notes/2026-09-02`](../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md)
§ 7 as amended by
[`2026-09-03`](../design-notes/2026-09-03-working-set-knob-for-the-tick-budget-experiment.md).

| knob | default | meaning |
|---|---|---|
| `CHAT_TICK_HZ` | unset (0) | tick rate; `30` for the experiment, unset or `0` for the baseline. Every other knob in this table is read only when it is non-zero |
| `LOGIC_NS_PER_ENTITY_TICK` | 0 | spun per live session per tick — the 10–100 µs per player budget |
| `LOGIC_NS_PER_MSG` | 0 | spun per inbound chat frame — the handler cost |
| `LOGIC_BYTES_PER_ENTITY` | 64 | each session's state block; the tick and the handler read-modify-write it one cache line at a time. Not a positive multiple of 64: the server prints an error and exits 1. 64 isolates the spin knobs; 4096 at 10k sessions streams 40 MB per tick from DRAM |
| `CHAT_TICK_DUMP` | unset | write the raw per-period histograms here at shutdown |
| `CHAT_TICK_MODE` | `immediate` | `immediate`: a chat frame is broadcast in the batch it arrives in, as always. `coalesce`: it is appended to its room's tick buffer and every member gets the buffer as one `S_TICK` frame at the tick — one `send()` per player per tick instead of one per recipient per input. Stage C, [`design-notes/2026-09-03-stage-c`](../design-notes/2026-09-03-stage-c-tick-coalesced-delivery.md). `coalesce` without `CHAT_TICK_HZ` exits 1 (`CHAT_TICK_MODE=coalesce needs CHAT_TICK_HZ`); any value other than the two exits 1 |

At shutdown the server prints, per tick period: time in the I/O drain, in
the tick function, and in the flush passes, plus the number of `epoll_wait`
returns per period and the overrun count. Those are the primary numbers of
the experiment; the client cannot see them. A tick that ends past deadline
plus period counts as an overrun and the deadline is reset from now rather
than caught up, so the drain is never starved by back-to-back ticks. The
header is meant to be shared unchanged with every server that joins the
comparison, which is why it uses no STL and no engine headers. Today only
`server.cpp` includes it; stage B § 5 copies it unchanged into the io_uring
server, and that is not done yet. Change both copies or neither. See [`doc/tick_logic.md`](doc/tick_logic.md).
`client-bench/tools/ticksweep.py` runs the stage A grid.

### The result worth carrying forward

| | `immediate` | `batch` |
|---|---:|---:|
| ceiling | ~700k deliveries/s | **byte-bound at ≈1.78 GB/s**: 1.70M deliveries/s at 1024 B, 3.50M at 512 B ([`2026-09-01`](../result-notes/2026-09-01-where-the-epoll-server-saturates.md)). The 2M figure stated here before was the single-process client's limit and is withdrawn |
| p50 at 1.4M/s | 460.1 ms | **0.073 ms** |
| p50 at 2.0M/s | — | **0.102 ms** |
| p50 at 3.0M/s | — | 18.533 ms (past the ceiling) |
| p99.9 at 500k/s | 12.328 ms | **0.382 ms** |
| kernel share | 92–94% | 86–93%, falling as load rises |

The `immediate` knee was **a property of the design, not the machine** — at
1.4M deliveries/s both modes moved the same 28M frames at 100% of one core,
and only the latency differed, by a factor of 15,000. Measured three times; the third
run used a **fleet of client processes**, and it withdrew the single-process
numbers above 500k/s — one loadgen process was stamping receive times per
epoll batch and was itself inside the flow-control loop, so it reported 0.136 ms
where three processes carrying the same load reported 18.533 ms. Full tables
and method are in [`result-notes/`](../result-notes/); the instrument's own
traps are in [`client-bench/README.md`](../client-bench/README.md).

## Protocol

4-byte header, little-endian, no byte swapping — the same shortcut the real
project takes.

```
struct { uint16_t len; uint16_t type; }   // len = payload bytes, header excluded
```

The io_uring server's first data path speaks **this header, byte for byte**,
with the same frame types and payloads, including type 102. That is stage B's
parity decision
([`design-notes/2026-09-03-stage-b`](../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md)
§ 1, accepted, not built), made so one load generator and one verdict read
both servers. The header whose `size` counts itself, `[uint16 size][uint16 id]`,
is the product protocol of
[`server-uring/doc/10`](../server-uring/doc/10-realtime-server-architecture.md)
§ 7, deferred by that decision. `client-bench --proto` already switches
between the two conventions; both layouts are defined in one place,
[`client-bench/src/wire.h`](../client-bench/src/wire.h). An 8-byte header
`{size, opcode, sequence, flags, version}` was designed in May 2026 and never
built; that spec is kept as dated deliberation under
[`design-notes/unbuilt-specs-2026-05/`](../design-notes/unbuilt-specs-2026-05/).

| type | direction | meaning |
|---|---|---|
| 1 `C_SET_NICK` | → | set nickname |
| 2 `C_JOIN` | → | join room (nickname required first) |
| 3 `C_CHAT` | → | chat to current room |
| 100 `S_NOTICE` | ← | system message |
| 101 `S_CHAT` | ← | `nick: text` |
| 102 `S_TICK` | ← | stage C only (`CHAT_TICK_MODE=coalesce`): everything the room said during one tick, as `[u16 len][nick: text]` entries; one frame per member per tick, capped at 32 KiB |

## The lessons

All eight are marked `LESSON n` in `server.cpp`, so the code and this list
cross-reference. Lessons 1–6 came out of writing the server; 7 and 8 came out
of measuring it, which is why their tags are scattered across several sites
rather than sitting at one function — lesson 8 in particular touches
`broadcast()`, the recv path, `flush_dirty()` and the main loop's tail
ordering, and none of those reads as related without the tag.

1. **The `EAGAIN` drain loop.** Under level-triggered epoll, looping `recv()`
   until `EAGAIN` is an optimization — read once and return, and `epoll_wait`
   re-reports the fd. Under **edge-triggered it is mandatory**: the edge already
   fired, unread bytes produce no further notification, and the connection
   hangs forever. This is *the* difference between the two modes.

2. **`EAGAIN` on send is not an error.** It means the kernel socket buffer is
   full. Keep the unsent tail, arm `EPOLLOUT`, return.

3. **Never leave `EPOLLOUT` permanently armed.** A socket is writable almost
   always, so a permanent `EPOLLOUT` turns `epoll_wait` into a 100%-CPU spin.
   Arm on partial send, disarm the instant the buffer drains.

4. **TCP is a byte stream, not a message stream.** One `recv()` can yield half
   a frame, or three and a half. `chatcli.py dribble` proves the parser handles
   it.

5. **Never `close()` mid-iteration.** Mark doomed, reap after the tick. Closing
   inline invalidates the container you're walking — and the fd number is
   immediately reusable, so a later event in the *same batch* can land on a new
   connection that inherited the number.

6. **The `EMFILE` trap.** Out of fds means `accept4()` keeps failing while the
   listener stays readable, so level-triggered epoll re-reports it forever: a
   100%-CPU livelock serving nobody. Fix: hold one fd in reserve, release it to
   accept the pending connection, close it politely, re-take the reserve.

7. **Backpressure is invisible on loopback by default.** The kernel auto-tunes
   `SO_SNDBUF` to ~2.5 MB, so `send()` swallows everything and you never see
   `EAGAIN` at all. The first slow-reader run pushed 1.4 MB and triggered
   nothing. Shrink `SO_SNDBUF` (hence `CHAT_SNDBUF`) *and* set the client's
   `SO_RCVBUF` **before `connect()`** — set afterwards it's cosmetic, because
   the receive window is negotiated during the handshake.

8. **Never `send()` inline while walking the room.** Queue into each
   recipient's buffer during the walk, then flush once at the end of the epoll
   batch. Sending inline holds the event loop inside syscalls while events pile
   up behind it, and the backlog — not CPU exhaustion — is what produces the
   collapse.

   The cleanest statement of the cost is that **it is not a throughput cost at
   all.** At the same offered load the two modes delivered 28,003,573 frames
   (batched) and 28,015,074 frames (inline) — the same work, in the same
   second — and reported p50 **0.031 ms** and **460.1 ms**. Inline `send()`
   does not reduce what the server can push. It makes every delivery wait out
   the backlog. And the damage appears in the tail long before the median: at
   rate 5, at 79% of one core, both modes report p50 0.022 ms while the p99.9
   is 0.382 ms batched and **12.328 ms** inline.

   Batching also gets *better* under load, because more messages accumulate per
   batch and coalesce into one `send()`. And it dissolves lesson 5b outright:
   with the flush deferred, a send failure can no longer doom a connection
   while the member set is being iterated.

   This one was found by asking whether the baseline was a fair opponent for
   io_uring. It was not — publishing the inline number would have credited
   io_uring with a win that plain epoll could take for itself.

### The bug worth the whole exercise

`reap_doomed()` originally used a range-`for` over `g_doomed`. The "X left"
notice it sends is a broadcast; a broadcast can hit the send cap on *another*
client, which dooms it, which `push_back`s onto `g_doomed` — the vector being
iterated. ASan caught the heap-use-after-free on the first slow-reader run.

This is a **cascading-cleanup** hazard, not an epoll hazard, and it will exist
verbatim in the io_uring version. Finding it here cost minutes; finding it
there would have meant untangling it from CQE ordering at the same time. That
is the entire argument for building this first.

Fix: index loop re-reading `size()` each iteration, so connections doomed
*during* the reap are cleaned up in the same pass.

## What ports to io_uring, and what doesn't

**Ports as-is** — this is the payload of the exercise:

- frame parsing and the partial-frame state machine
- room membership, broadcast fan-out, join/leave ordering
- the doomed-list / deferred-reap discipline and its cascade hazard
- backpressure policy (cap the pending buffer, drop and close)
- `MSG_NOSIGNAL` / SIGPIPE handling

**Does not port** — different failure modes entirely:

- readiness itself. io_uring is *completion*-based: no `EAGAIN` loop, no
  `EPOLLOUT` arming. Those disappear.
- buffer ownership. Here `std::string` is yours the whole time. There, a
  buffer handed to the kernel is untouchable until the CQE arrives — the
  dominant new bug class, and the reason `sds::ring_buffer` is non-movable.
- cancellation. Multishot ops must be cancelled and drained on teardown;
  `epoll_ctl(DEL)` has no equivalent.
- `std::string::erase(0, n)` per frame is an O(n) memmove. Fine here,
  replaced by `sds::ring_buffer` there.

## Scope discipline

Timeboxed to one week. Done means: accept, framing, rooms, broadcast, clean
disconnect, and a forced partial-send path. All six are verified above.
**Then stop and go back to `server-uring`.**
