# server — the epoll control group on the STL

> **Status:** landed
> **Source:** `server.cpp` (one translation unit) + `tick_logic.h`; built by `Makefile` as `server` (measure) and `server-asan` (correctness)
> **Namespace:** none (a program, not a library); the tick hooks are `tick::`
> **Depends:** [`tick_logic`](tick_logic.md); the C++20 standard library; Linux `epoll`, `signalfd`, `epoll_pwait2` (tick mode only)

## Purpose

The single-threaded, level-triggered `epoll` chat server every io_uring
number is compared against. It owns the protocol logic (framing, rooms,
broadcast, backpressure, disconnect ordering) in its plainest form, on the
STL, so a difference measured against it is a difference in the I/O
mechanism and not in the container code. The control configuration is
stated once, in [`../../result-notes/README.md`](../../result-notes/README.md)
§ The control.

## API

A program. Its interface is the command line, the environment and the wire.

```
./server [port=9000]

CHAT_FLUSH=batch             one flush pass per epoll batch (LESSON 8); any other value or unset = immediate
CHAT_MAX_CONNS=<n>           connection cap, default 4096; raises RLIMIT_NOFILE soft to n + 64
CHAT_QUIET=1                 suppress the per-accept log line (a total every 1000 accepts instead)
CHAT_SNDBUF=<bytes>          force SO_SNDBUF on accepted sockets (LESSON 7 test affordance)
CHAT_TICK_MODE=immediate|coalesce   stage C delivery; needs CHAT_TICK_HZ (see tick_logic.md)
CHAT_TICK_HZ, LOGIC_NS_PER_ENTITY_TICK, LOGIC_NS_PER_MSG,
LOGIC_BYTES_PER_ENTITY, CHAT_TICK_DUMP                     read by tick::init, see tick_logic.md
```

Wire: a 4-byte little-endian header `{u16 len; u16 type}`, `len` excluding
the header, then `len` payload bytes (`server.cpp:50-54`).

| type | direction | handler |
|---|---|---|
| 1 `c_set_nick` | in | nick = first 31 bytes of payload; replies `S_NOTICE "nick set to …"` |
| 2 `c_join` | in | needs a nick; room = first 63 bytes; leaves the old room with a `"<nick> left"` notice, joins, replies `"joined <room>"`, notifies the room `"<nick> joined"` |
| 3 `c_chat` | in | needs a room; `tick::on_msg(fd)`; broadcasts `S_CHAT "<nick>: <text>"` to every member including the sender, or under `coalesce` appends `[u16 len][line]` to the room's tick buffer |
| 100 `s_notice` | out | system message |
| 101 `s_chat` | out | `nick: text` |
| 102 `s_tick` | out | `coalesce` only: one frame per member per tick holding every `[u16 len][line]` the room said that tick; payload capped at `k_tick_cap` = 32 KiB |

Constants (`server.cpp:66-72`, `:143`): `k_max_payload` 1024,
`k_send_cap` 256 KiB, `g_max_conns` 4096, `k_tick_cap` 32 KiB.

Log lines a run is read by: `[cfg ]` per knob at boot, `[conn]`, `[disc]`,
`[drop] fd=N send buffer over cap (B), closing`, `[drop] connection cap
reached, refusing fd=N`, `[warn]` (oversize frame, unknown type, recv
backlog), `[err ]`, `[stop]`, and at shutdown the `[tick]` report.

## Invariants

- **One thread, one blocking point.** Every source of work is an fd in one
  epoll set, signals included (`signalfd`). Without a tick the wait is
  `epoll_wait(-1)`; with one it is `epoll_pwait2` bounded by
  `tick::timeout_ns()`.
- **Loop order per wake** (`server.cpp:698-769`): wait; `drain_begin`;
  handle every event (accept, signal, error/hangup, `EPOLLOUT`, `EPOLLIN`);
  `drain_end`; `maybe_tick` (with `flush_tick_rooms` under `coalesce`);
  `flush_begin`; batch mode: `flush_dirty`, `reap_doomed`, `flush_dirty`;
  immediate mode: `reap_doomed`; `flush_end`. The order is LESSON 8's; the
  second flush carries the `"left"` notices the reap queued.
- **No close mid-iteration.** A failing connection is marked with `doom()`
  and closed only in `reap_doomed()`, after the batch (LESSON 5).
  `reap_doomed()` and `flush_dirty()` are index loops re-reading `size()`,
  because a reap's broadcast can doom more connections (LESSON 5b).
- **Backpressure is drop and close.** A frame that would take `out` past
  256 KiB dooms the receiver with the `[drop] … over cap` line
  (`server.cpp:188`, and `:204` for tick frames). That line is what the
  saturation note counts.
- **`EPOLLOUT` is armed only while `out` is non-empty** (LESSON 3,
  `update_epoll_mask`).
- **Every fd is non-blocking from birth** (`SOCK_NONBLOCK` on `socket()`
  and `accept4()`), and every `send()` passes `MSG_NOSIGNAL`.
- **Measurement logic is frozen.** A behaviour change here voids
  comparability with every recorded run. Comments and docs move freely.

The eight lessons are marked `LESSON n` in the code and explained in
[`../README.md`](../README.md) § The lessons:

| lesson | where in `server.cpp` |
|---|---|
| 1 drain to `EAGAIN` | `on_readable`, :394 |
| 2 `EAGAIN` on send is not an error | `flush_send`, :228 |
| 3 never leave `EPOLLOUT` armed | `update_epoll_mask`, :153 |
| 4 TCP is a byte stream | `parse_frames`, :367 |
| 5 never `close()` mid-iteration; 5b the reap cascades | `doom`, :170; `broadcast`, :251; `reap_doomed`, :525 |
| 6 the `EMFILE` trap | `on_accept`, :469; reserve fd :93; `RLIMIT_NOFILE` :652 |
| 7 backpressure invisible on loopback | `g_sndbuf`, :95 |
| 8 never `send()` inline while walking the room | `g_batch_flush`, :103; `broadcast` :251; `on_readable` :425; `flush_dirty` :433; loop tail :754 |

## Errors & edge cases

| Condition | Behaviour |
|---|---|
| `len > 1024` | `[warn] … oversize frame`, doom |
| unknown type | `[warn] … unknown type`, doom |
| `in` would pass 1024 + 4 + 64 KiB | `[warn] … recv backlog too large`, doom. Cannot happen with well-formed frames: parse leaves less than one frame |
| `recv()` returns 0, or `EPOLLERR`/`EPOLLHUP` | doom. Unread bytes that arrived with `EPOLLHUP` are dropped, by policy |
| send queue would pass 256 KiB | `[drop] … over cap`, doom |
| `g_conns.size() >= g_max_conns` at accept | `[drop] connection cap reached`, fd closed |
| `EMFILE`/`ENFILE` on accept | release the reserve fd, accept and close one pending connection, re-take the reserve |
| room tick buffer would pass 32 KiB | the input is dropped and counted (`[tick] coalesce: … inputs dropped`); the client's fan-out gate then voids the run |
| `CHAT_TICK_MODE=coalesce` without `CHAT_TICK_HZ` | `CHAT_TICK_MODE=coalesce needs CHAT_TICK_HZ` on stderr, exit 1 |
| `CHAT_TICK_MODE` neither `immediate` nor `coalesce` | `CHAT_TICK_MODE must be immediate or coalesce`, exit 1 |
| `tick::init` fails | exit 1 (see [`tick_logic.md`](tick_logic.md)) |
| `SIGINT`/`SIGTERM` | `[stop] signal N received`, the loop ends after the current batch's tail, `[tick]` report, `[stop] clean shutdown` |

## Known defects

Recorded, not fixed: fixing any of them is a behaviour change to the
measured server (see Invariants).

- **A non-numeric `CHAT_MAX_CONNS` parses as 0** (`atoll`), and a cap of 0
  refuses every connection. The `[cfg ] connection cap = 0` line is the only
  sign.
- **`epoll_pwait2` has no fallback.** On a kernel or libc without it the
  first tick-mode wait fails, `perror("epoll_wait")` prints, and the loop
  ends with a clean-shutdown banner. Without `CHAT_TICK_HZ` the call is never
  made.
- **A session whose fd is at or past the tick arena's slot count is outside
  the tick**: `session_add`/`on_msg` return early for it, silently. The arena
  is sized `CHAT_MAX_CONNS + 64`, and the cap check counts connections, not
  fd numbers, so this needs some other part of the process to hold many fds.

## Notes

- `std::string::erase(0, n)` per frame and per partial send is an O(n)
  memmove. It is part of what was measured; `server_sds.cpp` is the build
  without it ([`server_sds.md`](server_sds.md)).
- `tick_logic.h` must stay STL-free and engine-free, because the io_uring
  server is to include it unchanged. See [`tick_logic.md`](tick_logic.md).
- Build flags: `make` is `-std=c++20 -g -O2 -DNDEBUG -Wall -Wextra
  -Wpedantic`; `make asan` is `-O1` with ASan + UBSan and roughly halves
  throughput. Never record a number from `server-asan`.

## Test plan

No automated test. CI builds `server` (`make -C server-epoll`) and never
runs it. The behavioural checks are manual runs of
`../../client-bench/chatcli.py` (`verify`, `dribble`, `load`,
`slowreader`), recorded in [`../README.md`](../README.md) § Verified
results, and every measurement in [`../../result-notes/`](../../result-notes/)
gates on the load generator's verdict.
