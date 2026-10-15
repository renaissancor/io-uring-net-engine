# CLAUDE.md — engine-uring

Operating notes for Claude. The README is for the human; this is the fast path
for *me*. Keep it short — point to docs for depth, record only what isn't
obvious from the code.

## What this is

The primitive layer (`sds::` containers, `lnx::` atomics and mutex, a packet
pool, a scope profiler, `LNX_CHECK` + `expected`) that `../server-uring/`
builds its runtime on. The repository's purpose is stated once, in
`../README.md`; the runtime shape is `../server-uring/doc/10-realtime-server-architecture.md`
(one acceptor + one worker room chat is its first milestone, planned as stage B
and not started). Dated design decisions live in `../design-notes/`;
`doc/<category>/<name>.md` describes each built source unit (map:
`doc/INDEX.md`). A unit doc describes the built unit; when it and the header
disagree, the header is right and the doc is fixed.

## Build / test

```bash
rtk make build                 # default preset (Debug + ASan + UBSan)
rtk make test                  # build + ctest
rtk make build PRESET=floor    # gcc-12 floor — the hard compiler floor; keep it green
rtk make build PRESET=release  # no sanitizers
```

Build dirs are `build/<preset>/`. Run one test binary directly with an absolute
path (`cd` does not persist across Bash calls): `build/default/tests/iouring_net-test "[sds]"`.
`server-uring` has no presets; its binary is `uring_server-test` under its own
CMake build (see `../server-uring/README.md`).

## Hard rules (these override instinct)

- **No STL.** View types, traits, and C-library funcs are fine. **Banned:**
  STL containers, smart pointers, `std::function`, exceptions, streams,
  `<format>`, and **`std::` sync types** (`std::atomic`/`mutex`/…). Use the
  project's `lnx::atomic32/64`, `lnx::mutex`, `sds::` containers. See
  `doc/04-coding-style.md`.
- **Scalar aliases are `u08`/`i08`, not `u8`/`i8`** (`src/types.h`); also
  `u16/u32/u64`, `i16/i32/i64`, `byte`, `usize`, `isize`. `u8` will not compile.
- **Namespaces:** `lnx::` = raw POSIX/Linux primitives (atomic, mutex, thread);
  `sds::` = generic data structures (personal library, domain-free); `app::` =
  domain/runtime (supervisor, acceptor, worker, mesh, session_table);
  `mem::` = pools. No umbrella namespace just to group a folder.
- **Naming:** Linux side is `snake_case`. Engine filenames are
  category-first (`profiler_scope.h`, not `scope_profiler.h`); `server-uring`
  chose role-first (`worker_ctl.h`), and that is the product's call.
- **`sds::ring_buffer` is non-copyable AND non-movable.** Anything embedding it
  (mailboxes, sessions) is pinned — store in `sds::static_vector` / fixed inline
  arrays owned by the supervisor (LANDLORD), never a movable container.
- **Do not introduce a large AoS `struct session { recv_ring; send_ring; }` in
  the engine** — inline rings blow up BSS. The product's data-path plan
  (`../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md` § 2) chooses
  an `mmap`-backed slab of records with per-session rings; that is
  `server-uring`'s call, made in `../server-uring/doc/10-realtime-server-architecture.md` § 4.

## Architecture invariants (never break)

One fd → one owner thread. One room/world state → one owner thread. The owning
worker parses and executes its own packets in-thread. Cross-thread = SPSC
message passing (`sds::pipe` framed by `../server-uring/src/mesh.h`), never shared mutable state on the hot
path. Gameplay packets valid only after `S_ENTER_WORLD_OK`. DB/auth deferred
(fake guest identity in v1).

## Workflow

- **Verify before claiming done:** `rtk make test` green here, and the
  install-prefix round trip (`../server-uring/README.md`) still configures.
  Prefer the floor preset for a final check. There is no server binary in this
  component.
- **Delegate context-free extraction/mechanical edits to Codex** (see project
  memory); keep design, review, and commits on Claude.
- **Commits:** conventional subject + git trailers (`Constraint:` / `Rejected:`
  / `Confidence:` …) per the global commit protocol. Branch off `main`; commit
  only when asked. End messages with the `Co-Authored-By` trailer.

## Watch out

- Once a loop blocks in `io_uring_wait_cqe` (today `server-uring`'s engines
  only `yield()`; no io_uring call exists there yet), an atomic stop flag alone
  won't wake it. `../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md` § 3 decided the wake: a tick-bounded
  `io_uring_wait_cqe_timeout` plus an eventfd for adoption. See
  `../server-uring/doc/10-realtime-server-architecture.md` § 9.
- Specs for the May 2026 designs that were never built (two-tier reactor,
  8-byte header, typed packets, memory tiers) were moved out of `doc/` to
  `../design-notes/unbuilt-specs-2026-05/` on 2026-09-02. Everything left in
  `doc/` describes built code; when it conflicts with a header, the header wins.
