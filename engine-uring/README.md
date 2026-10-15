# engine-uring

The primitive library under the project's io_uring server. It builds one
static library, `iouring_net` (CMake package `iouring_net::iouring_net`):
thirteen units of atomics, mutexes, ring buffers, containers, a packet
pool, a thread wrapper and a profiler. Why the project exists is in the
root [`README.md`](../README.md).

The runtime is not here. The supervisor / acceptor / worker threads, the
mesh between them (`sds::pipe` framed by
[`../server-uring/src/mesh.h`](../server-uring/src/mesh.h)) and the
session table live in [`../server-uring/`](../server-uring/), which
consumes this library through its install prefix. Its shape and
ownership invariants are in
[`../server-uring/doc/10-realtime-server-architecture.md`](../server-uring/doc/10-realtime-server-architecture.md).

---

## Quick start

Verified on Ubuntu 24.04 / WSL2 (kernel 6.6+) with `liburing-dev >= 2.5`.
Floors are in [`doc/02-build-and-toolchain.md`](doc/02-build-and-toolchain.md);
the distro-aware install runbook is
[`doc/06-system-setup.md`](doc/06-system-setup.md).

```bash
make hello                     # configure + build + run examples/hello
make test                      # configure + build + ctest (default preset)
make test-sds                  # configure + build + run only [sds] tests
make test  PRESET=floor        # same, but on the g++-12 floor preset
make build PRESET=release      # release build, no sanitizers
make help                      # list every target
```

The `make` targets are thin wrappers around `cmake --preset …`,
`cmake --build --preset …`, and `ctest --preset …`; the raw CMake
commands work too. Build directories live under `build/<preset>/` and
are gitignored.

---

## Why this exists

Three predecessor repositories live at `~/CLionProjects/`:

| Repo               | What it is                                              |
|--------------------|---------------------------------------------------------|
| `IOCP_Rookiss`     | Engine primitives: 47-class memory pool, sync, deadlock |
| `SelectServer`     | `select()`-based game servers (FighterOOP, StarServer)  |
| `WindowsLibrary`   | Utility layer: atomics, mutexes, threads, smart ptrs    |

All three are Windows-bound. The systems-level lessons in them — memory
pools, lock-free stacks, packet framing — are OS-agnostic at the
conceptual layer. This library carries the ones that are built over to
POSIX and modern C++.

The Windows repos remain as **read-only architectural references**. Nothing
in this repo links against them.

---

## Scope

This library's scope is the primitives. It has no reactor, transport,
session or framing unit; the only `io_uring` code in it is the echo smoke
test, `tests/net/echo_smoke_test.cpp`.

What it provides today:

- **Foundation** — `types.h` scalar aliases, `LNX_CHECK` / `LNX_TRAP`
  (`check.h`), the `expected` / `unexpected` aliases over `tl::expected`.
- **Sync** — `lnx::atomic32` / `atomic64` / `atomic_ptr`, `lnx::mutex`,
  `lnx::shared_mutex` and their guards. **No `std::` sync types** — see
  the No-STL policy in
  [`doc/04-coding-style.md`](doc/04-coding-style.md).
- **Data structures** — `sds::ring_buffer<N, Sync>`, `sds::pipe<N>` (the
  SPSC ring the mesh uses), `sds::static_vector`, `sds::malloc_vector`,
  `sds::cstr_hash_map`.
- **Memory** — `mem::packet_pool`: three fixed buckets over one
  per-thread `mmap` region.
- **Runtime and diagnostics** — `lnx::thread`, `profiler::scope`.

The product milestone (an acceptor and one worker carrying room chat,
with gameplay packets gated behind `S_ENTER_WORLD_OK`) belongs to
`server-uring`; see
[doc/10](../server-uring/doc/10-realtime-server-architecture.md) § 5.
Out of scope for the library: game logic, login/auth, persistence, TLS,
and Windows compatibility shims. Benchmark claims about the io_uring
server wait for its data path; the hypothesis they will test is
[`../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md`](../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md).

---

## Reading order

Documentation is split into three trees:

- **`doc/`** — the guides (`00`–`08`) and one doc per source unit,
  mirroring `src/`. A `doc/<unit>.md` describes the built unit; when it
  and the header disagree, the header is right and the doc is fixed.
  [`doc/INDEX.md`](doc/INDEX.md) is the map.
- **[`../design-notes/`](../design-notes/)** — the dated decision journal
  (the *why*: rationale, alternatives, rejected ideas, and the specs of
  units that were never built). Read for context; never a build
  dependency.
- **`src/`** — the code.

Start with [`doc/INDEX.md`](doc/INDEX.md), then
[`doc/00-overview.md`](doc/00-overview.md), and
[`../server-uring/doc/10-realtime-server-architecture.md`](../server-uring/doc/10-realtime-server-architecture.md)
for the runtime shape.

```
doc/
├── INDEX.md                          # unit map + dependency order (start here)
├── TEMPLATE.md                       # unit doc template
├── README.md                         # guide index
├── 00-overview.md … 08-test-strategy.md          # project guides
├── types.md  check.md                            # tier-0 unit docs
└── error/  sync/  sds/  memory/  runtime/  diagnostic/   # unit docs, mirror src/

../design-notes/                      # dated decision journal (repo root)
```

Unit docs follow [`doc/TEMPLATE.md`](doc/TEMPLATE.md). The `app::`
runtime layer is documented in `server-uring`
([`../server-uring/doc/INDEX.md`](../server-uring/doc/INDEX.md)).

---

## Status

**Landed and tested.** 96 test cases in one binary. CI runs them under
ASan + UBSan on the `g++-12` floor (Ubuntu 22.04), plain Release and TSan
on Ubuntu 24.04, and then builds and tests `server-uring` against the
installed engine
([`doc/07-ci-and-reproducibility.md`](doc/07-ci-and-reproducibility.md)).

- Build scaffolding — CMake, presets, deps graph, install/export with a
  `FILE_SET` header allowlist, devcontainer, `examples/hello/`.
- Primitives — the thirteen units in [`doc/INDEX.md`](doc/INDEX.md).
  No transport unit exists.
- `sds::pipe` is still in this library. Only the mesh framing
  (`../server-uring/src/mesh.h`), the session table and the role threads
  moved to `server-uring`, on 2026-08-31.

**Not started.** The io_uring data path is planned (stage B, accepted
2026-09-03) and not started; the last code commit to `server-uring` is
253e88a (2026-09-01). It is `server-uring`'s work, not this library's:
[`../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md).
