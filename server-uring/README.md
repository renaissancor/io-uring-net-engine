# server-uring — the product, growing on the engine

The chat/game server built **on top of** `engine-uring`. The runtime layer —
the 3-role supervisor / acceptor / worker boot spine, the SPSC thread mesh
(`sds::pipe` framed by `src/mesh.h`), and the acceptor's `app::session_table`
authority map — lives here with its tests, moved out of the engine tree the
day the boundary became consumable. The io_uring data path is planned (stage
B, accepted 2026-09-03) and not started; the last code commit to
server-uring (src or tests) is 2d1794b (2026-09-01). The build plan is
[`../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md).

The boundary rule is unchanged and now enforced by the build: the product
consumes the engine through `find_package(iouring_net)` against an install
prefix, and never through a relative include into `../engine-uring/`. If a
header is missing, the fix is amending the engine's public `FILE_SET` — a
reviewable one-line boundary change — not reaching around it.

## Build

```bash
# 1. install the engine to a prefix
cmake -S ../engine-uring -B build/engine -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine
cmake --install build/engine --prefix "$PWD/prefix"

# 2. configure this against that prefix — the ONLY path to the engine
cmake -S . -B build/server -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/prefix"
cmake --build build/server
ctest --test-dir build/server
```

There is deliberately **no top-level `CMakeLists.txt`** tying the components
together — the moment one exists, `add_subdirectory(../engine-uring)` becomes
the path of least resistance and the install/export contract stops being
tested by anything. The round trip above runs in CI
(`.github/workflows/ci.yml`, job `engine-and-server`) on every push.

The worker-count knob moved here with the roster:
`-DIOURING_NET_WORKER_COUNT=4` at configure time produces a variant binary so
a worker-count sweep stays cheap to benchmark (see `src/roster.h`).

## Layout

- `src/` — the runtime: supervisor/acceptor/worker engines and controls,
  thread roles, session table, mesh, roster. `main.cpp` builds `uring-server`.
- `tests/` — Catch2 suite for the mesh, session table, and worker control,
  linking the same objects the server ships: 18 `TEST_CASE`s (mesh 9, session
  table 6, worker_ctl 3). `main.cpp` and the acceptor are not exercised by
  any test.
- `doc/` — [`10-realtime-server-architecture.md`](doc/10-realtime-server-architecture.md)
  (the runtime shape, ownership invariants, v1 milestone) and per-unit specs
  as they land.

## What the design docs say, and how much of it survives

[`../design-notes/2026-05-14-project-split.md`](../design-notes/2026-05-14-project-split.md)
specifies the boundary criteria, what belongs on each side, and the contract
surface. Read it for the boundary. Ignore its repo topology: it argued for a
separate repository, that argument was rejected, and the banner at the top of
it says so.

The probe owed from the discarded earlier scaffold is `server-epoll`'s `server-sds` ([`../server-epoll/doc/server_sds.md`](../server-epoll/doc/server_sds.md)): it is built against the *installed* prefix, so a header missing from the public `FILE_SET` fails CI. CI builds it and never runs it, so bytes do not yet round-trip through the installed `sds::ring_buffer<N, ring_sync::single>` the socket path will use at test time. The `ring_sync::spsc` instantiation is exercised at test time by this directory's mesh tests, because `sds::pipe` is an alias for it (`engine-uring/src/sds/pipe.h:40`).
