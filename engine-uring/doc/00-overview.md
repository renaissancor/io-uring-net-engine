# 00 — Overview

This is the entry point for `engine-uring`. It covers what the component
is, the units it builds, the tenets they follow, and what it leaves out.
The project's purpose statement is in the root
[`README.md`](../../README.md) and is not repeated here.

---

## What this component is

`engine-uring` builds one static library, `iouring_net`, exported as the
CMake package `iouring_net::iouring_net`. It holds thirteen units:
foundation headers (`types`, `check`, `error/expected`) and primitives
(atomics, mutexes, ring buffers, containers, a packet pool, a thread
wrapper, a profiler). The list, with sources, docs and dependencies, is
[`INDEX.md`](INDEX.md). This page does not restate it.

The engine has no reactor, transport, session or framing unit. The only
`io_uring` code in this directory is the echo smoke test,
`tests/net/echo_smoke_test.cpp`.

The runtime lives in [`../../server-uring/`](../../server-uring/): the
supervisor, acceptor and worker threads, the mesh between them, and the
session table. It consumes this library through
`find_package(iouring_net)` against an install prefix, never through a
relative include, and CI checks that boundary (see
[`07-ci-and-reproducibility.md`](07-ci-and-reproducibility.md)). The
runtime shape and the ownership invariants are in
[`../../server-uring/doc/10-realtime-server-architecture.md`](../../server-uring/doc/10-realtime-server-architecture.md)
§ 3 and § 4. The library/product split is recorded in
[`../../design-notes/2026-05-14-project-split.md`](../../design-notes/2026-05-14-project-split.md).

---

## Layer map (built)

```
┌──────────────────────────────────────────────────────────────────────┐
│  server-uring (not in this directory)                                │
│  supervisor · acceptor · worker · mesh · session_table               │
├──────────────────────────────────────────────────────────────────────┤
│  Tier 1: primitives                                                  │
│  lnx::atomic32/64/atomic_ptr · lnx::mutex/shared_mutex + guards ·    │
│  lnx::thread · sds::ring_buffer · sds::pipe · sds::static_vector ·   │
│  sds::malloc_vector · sds::cstr_hash_map · mem::packet_pool ·        │
│  profiler::manager/scope                                             │
├──────────────────────────────────────────────────────────────────────┤
│  Tier 0: foundation                                                  │
│  types.h aliases · LNX_CHECK / LNX_TRAP · expected / unexpected      │
├──────────────────────────────────────────────────────────────────────┤
│  Platform                                                            │
│  POSIX (pthreads, mmap, clock_gettime) · {fmt} · tl::expected ·      │
│  liburing (linked; used only by the echo smoke test)                 │
└──────────────────────────────────────────────────────────────────────┘
```

Per-unit dependencies are in [`INDEX.md`](INDEX.md).

### Provenance of the built units

Where a unit descends from one of the Windows reference repositories, its
unit doc cites the original `path:line`. In short:

| Unit | Origin | Reference |
|---|---|---|
| `sds::ring_buffer` | Port | `WindowsLibrary/Library/Include/RingBuffer.h:5` |
| `sds::malloc_vector` | Port | `WindowsLibrary/Library/Include/malloc_vector.h:5` |
| `sds::cstr_hash_map` | Port | `WindowsLibrary/Library/Include/cstr_hash_map.h:5` |
| `profiler::scope` | Port | `WindowsLibrary/Library/Include/Profiler.h:5`, with `clock_gettime(CLOCK_MONOTONIC)` in place of `QueryPerformanceCounter` |
| `lnx::mutex` / `shared_mutex` | Rewrite over `pthread_mutex_t` / `pthread_rwlock_t` | `WindowsLibrary/Library/Include/WinMutex.h:7`, `IOCP_Rookiss/Engine/Mutex.h:5` |
| `lnx::atomic*` | Rewrite over `__atomic_*` builtins | `WindowsLibrary/Library/Include/WinAtomic.h:6`, `IOCP_Rookiss/Engine/Atomic.h:5` |
| `mem::packet_pool` | New. Three buckets over one per-thread `mmap` region. Its ancestor is the unbuilt May 2026 spec [`network-packet_pool.md`](../../design-notes/unbuilt-specs-2026-05/network-packet_pool.md) | none |

### Planned, not built

The May 2026 plan also listed `memory_pool`, `object_pool`,
`stl_allocator`, `serial_buffer`, `indexed_heap`, `lock_free_stack`,
`leak_tracker`, `deadlock_profiler`, `guard_overflow`, `log::logger`, a
reactor, a job queue, a thread context, and a network layer (service,
listener, session, packet framing, packet handler). None of these exist.
Their paper designs are in
[`../../design-notes/unbuilt-specs-2026-05/`](../../design-notes/unbuilt-specs-2026-05/).
The packet handler was taken out of the library plan because dispatch is
product-side; the imported product design is
[`../../design-notes/game-server/wiki/server/dispatch.md`](../../design-notes/game-server/wiki/server/dispatch.md).
The io_uring data path is planned for `server-uring`, not for this
library: the io_uring data path is planned (stage B, accepted
2026-09-03) and not started; the last code commit to `server-uring` is
07b3ebd (2026-09-01). The plan is
[`../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md).

---

## Design tenets

1. **Primitives for an owner-thread runtime.** The runtime keeps one fd and
   one room on one owner thread and passes messages over SPSC pipes
   ([`doc/10`](../../server-uring/doc/10-realtime-server-architecture.md)
   § 4). The engine supplies the pieces that shape needs: `sds::pipe` (an
   SPSC `ring_buffer`), the per-thread `mem::packet_pool`, and
   `lnx::thread`. The engine itself starts no threads.

2. **The runtime has three roles, and it lives in `server-uring`.** The
   supervisor, acceptor and worker boot from `server-uring/src/main.cpp`.
   The worker count is a compile-time knob (`k_worker_count` in
   `server-uring/src/roster.h`, 1..8). Rooms live on worker 0. See
   [`doc/10`](../../server-uring/doc/10-realtime-server-architecture.md)
   § 3.

3. **Errors.** Programming errors trap through the always-on `LNX_CHECK`
   ([`check.md`](check.md)). Exceptions are not used for control flow.
   They are not compiled out: no target passes `-fno-exceptions`. The
   documented plan for I/O failure is `expected<T, std::error_code>`
   through the project alias in `src/error/expected.h`. Nothing in `src/`
   returns an `expected` yet ([`error/expected.md`](error/expected.md)).

4. **No hidden allocations on the hot path.** Hot-path storage comes from
   `mem::packet_pool` or from fixed-capacity `sds::static_vector` and
   `sds::ring_buffer`. `sds::malloc_vector` (`malloc`) and
   `sds::cstr_hash_map` (`new`) allocate when they grow.

5. **Reference-repo traceability.** Every ported unit's doc cites the
   original `path:line`.

6. **Wire format.** The engine has no framing unit. The 4-byte
   `[u16 size | u16 id]` header that `server-epoll` and `client-bench`
   speak is defined in
   [`../../client-bench/src/wire.h`](../../client-bench/src/wire.h). The
   planned payload-byte parity with the Windows reference's 3-byte
   `[0x89][u8 size][u8 type]` header, and why it needs header
   normalization rather than "strip 0x89", is in
   [`../../design-notes/game-server/docs/04-protocol.md`](../../design-notes/game-server/docs/04-protocol.md)
   § "Parity with the Windows reference." Nothing tests it today.

7. **Namespaces.** `lnx::` wraps POSIX/Linux and compiler primitives
   (`atomic32`, `atomic64`, `atomic_ptr`, `mutex`, `shared_mutex`, the
   lock guards, `thread`, `this_thread`). `sds::` holds the data
   structures, `mem::` the packet pool, `profiler::` the profiler. The
   scalar aliases (`types.h`), the `expected` aliases and the `LNX_*`
   macros are at global scope. There is no umbrella namespace. The rules
   are in [`04-coding-style.md`](04-coding-style.md).

---

## Non-goals

- **Cross-platform.** Linux only. No `#ifdef _WIN32` shims.
- **TLS / HTTP / WebSocket.** Raw TCP with the custom framing only.
- **Game logic.** Rooms, players and sessions are not engine code. Room
  chat is `server-uring`'s milestone
  ([`doc/10`](../../server-uring/doc/10-realtime-server-architecture.md)
  § 5).
- **Async DNS, async file I/O, async timers as a public API.**
- **Windows compatibility.** None.
- **Stable ABI.** Static link or rebuild against your version.
- **Wait-free anything.** Lock-free is the bar.
- **Magic byte (0x89) in the packet header.** SelectServer's framer uses
  one; the 4-byte header in `client-bench/src/wire.h` does not.

---

## Build and kernel requirements

The language standard, compiler floors, dependency floors and kernel
floors are owned by
[`02-build-and-toolchain.md`](02-build-and-toolchain.md). Install steps
are in [`06-system-setup.md`](06-system-setup.md), CMake conventions in
[`05-cmake.md`](05-cmake.md), and what CI runs in
[`07-ci-and-reproducibility.md`](07-ci-and-reproducibility.md).

---

## Glossary

The runtime's words (worker, acceptor, supervisor, room, world, mesh) are
defined in
[`doc/10`](../../server-uring/doc/10-realtime-server-architecture.md)
§ 3a. The engine adds no terms of its own beyond its unit names.
