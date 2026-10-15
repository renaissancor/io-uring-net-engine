# doc/ — code map

**One file per source unit, mirroring `src/` 1:1.** The contract: a
doc/<unit>.md describes the built unit; when it and the header disagree, the
header is right and the doc is fixed.

A `doc/<path>.md` says what `src/<path>.h[/.cpp]` is, its exact public API,
the invariants callers must hold, what happens on each failure, and which
existing tests exercise it. A defect in the code is recorded in the doc
under "Known defects"; the doc does not paper over it.

What it is not: a specification to build from, or a record of what was
planned. Deliberation, including specs for code that was never written, is
dated and lives in [`../../design-notes/`](../../design-notes/). The
[`TEMPLATE.md`](TEMPLATE.md) gives the shape;
[`../../server-uring/doc/mesh.md`](../../server-uring/doc/mesh.md) is the
filled reference.

- **Project guides** (build, style, CI, tests) are at `doc/` root;
  [`README.md`](README.md) indexes them.
- **Sync rule:** a changed header means a changed doc in the same commit.

---

## Units, in dependency order

The Depends column lists the engine units each unit `#include`s, read from
the source. A unit's tier is the length of its longest include chain inside
the engine: tier 0 includes no other engine unit, and every unit includes
only units of a lower tier. Within a tier, order does not matter. External
dependencies are not listed here; each unit doc names them.

| Tier | Unit | Source | Depends | Doc |
|---|---|---|---|---|
| 0 | `types` | `src/types.h` | none | [types.md](types.md) |
| 0 | `check` | `src/check.h` | none | [check.md](check.md) |
| 0 | `error/expected` | `src/error/expected.h` | none (`tl::expected`) | [error/expected.md](error/expected.md) |
| 0 | `sync/atomic` | `src/sync/atomic.h` | none | [sync/atomic.md](sync/atomic.md) |
| 0 | `sds/malloc_vector` | `src/sds/malloc_vector.h` | none | [sds/malloc_vector.md](sds/malloc_vector.md) |
| 0 | `sds/cstr_hash_map` | `src/sds/cstr_hash_map.h` | none | [sds/cstr_hash_map.md](sds/cstr_hash_map.md) |
| 1 | `sync/mutex` | `src/sync/mutex.h` | check | [sync/mutex.md](sync/mutex.md) |
| 1 | `runtime/thread` | `src/runtime/thread.h` | check | [runtime/thread.md](runtime/thread.md) |
| 1 | `sds/static_vector` | `src/sds/static_vector.h` | check, types | [sds/static_vector.md](sds/static_vector.md) |
| 1 | `sds/ring_buffer` | `src/sds/ring_buffer.h` | sync/atomic, types | [sds/ring_buffer.md](sds/ring_buffer.md) |
| 1 | `memory/packet_pool` | `src/memory/packet_pool.{h,cpp}` | types, check (`{fmt}` in the .cpp) | [memory/packet_pool.md](memory/packet_pool.md) |
| 1 | `diagnostic/profiler_scope` | `src/diagnostic/profiler_scope.{h,cpp}` | sds/cstr_hash_map, sds/malloc_vector (`{fmt}` in the .cpp) | [diagnostic/profiler_scope.md](diagnostic/profiler_scope.md) |
| 2 | `sds/pipe` | `src/sds/pipe.h` | sds/ring_buffer, types | [sds/pipe.md](sds/pipe.md) |

Thirteen units, thirteen docs. `src/_placeholder.cpp` has no doc. It was
added so the static library had a translation unit before any real `.cpp`
existed; the target now also compiles `profiler_scope.cpp` and
`packet_pool.cpp`, so the placeholder is removable.

Every header above is in the install `FILE_SET` in
[`../CMakeLists.txt`](../CMakeLists.txt) and is installed under
`include/iouring_net/`.

### Above the engine — the runtime (in `server-uring`)

Identity and mesh vocabulary, mesh transport and authority, thread control
blocks and engines, and the supervisor live in
[`../../server-uring/`](../../server-uring/) with their own code map at
[`../../server-uring/doc/INDEX.md`](../../server-uring/doc/INDEX.md). They
consume the engine only through its installed headers: server-uring's
CMake finds it with `find_package(iouring_net CONFIG)` against an install
prefix.

---

## History of this tree

Until 2026-09-02 this directory also held fourteen specs written under a
build-from-spec contract that the tree later abandoned. Most describe units
that were never built. The exception is `sync-sync_primitives`: most of what
it specifies was later built as `sync/atomic` and `sync/mutex`. They are
now dated deliberation:
[`../../design-notes/unbuilt-specs-2026-05/`](../../design-notes/unbuilt-specs-2026-05/).

Reconciling the surviving docs to their headers corrected drifts worth
remembering: `ring_buffer`'s doc described a retired growable ring; `check`
and `mutex` advertised an `LNX_DCHECK` that does not exist; `thread`'s API
sketch promised a name parameter and cached TID it does not have. A second
pass on 2026-10-15 corrected the dependency column above, `profiler_scope`'s
empty-summary value, `packet_pool`'s release checks, `cstr_hash_map`'s
allocation-failure behaviour, `malloc_vector`'s iterator category, and test
lists that named tests that were never written.
