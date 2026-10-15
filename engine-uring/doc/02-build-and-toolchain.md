# 02 — Build and toolchain

What this project builds *against*: language standard, kernel
requirements, dependency floors, and repository layout. This file
owns the toolchain and kernel floors; other guides link here for them.
No install commands or CMake configuration here.

For the *how* that pairs with this *what*:

- **`05-cmake.md`** — CMake target shape, warning set, sanitizer
  presets, `cmake/deps.cmake` resolution pattern.
- **`06-system-setup.md`** — distro-specific install runbook, smoke
  tests, kernel sanity check.
- **`07-ci-and-reproducibility.md`** — what CI runs,
  Dockerfile / devcontainer / `version-snapshot.txt`.
- **`08-test-strategy.md`** — what is tested, sanitizer policy.

---

## Targets and language standard

- **Language: C++20. Locked.** No C++23 features in the public
  surface. CMake: `target_compile_features(iouring_net PUBLIC
  cxx_std_20)` (`CMakeLists.txt:32`).
- The code uses no C++20 library facility by name today: no
  `<concepts>`, `<ranges>`, `<bit>` or `std::span` in `src/`.
  `std::jthread` and `std::stop_token` are banned by
  [`04-coding-style.md`](04-coding-style.md); threads are `lnx::thread`.
- **Formatting and `expected` are not used from libstdc++.** Both
  depend on stdlib versions newer than the gcc-12 floor:
  - `<format>` is incomplete in libstdc++-12 (compile-time string
    parsing missing); `std::expected` doesn't exist in libstdc++-12
    at all.
  - The project standardizes on `{fmt}` for all formatted output and
    `tl::expected` for the `expected<T, E>` API, regardless of which
    stdlib version a contributor's compiler ships with.
- **Polyfills:**
  - `tl::expected` — [`https://github.com/TartanLlama/expected`](https://github.com/TartanLlama/expected)
    (Sy Brand, header-only), tag `v1.1.0`. Always fetched by
    `FetchContent` in `cmake/deps.cmake:91-97`; no distro package is
    tried. Re-exported as the project `expected` alias in
    `src/error/expected.h`.
  - `{fmt}` — [`https://github.com/fmtlib/fmt`](https://github.com/fmtlib/fmt)
    (Victor Zverovich; the library `std::format` was modeled after).
    Floor is **fmt 10+** (for `fmt::println`, added in 10.0). Ubuntu
    24.04, Debian 12 and RHEL 9 ship 9.1; Fedora 39+ ships 10.
    `find_package(fmt 10 CONFIG QUIET)` falls through to
    `FetchContent` (tag `10.2.1`) where the distro is below floor
    (see [`05-cmake.md`](05-cmake.md)). Use `fmt::format`,
    `fmt::print`, `fmt::println`. Never `std::format` or `std::print`.
- **Why C++20 over C++23:** broader compiler/distro reach (Ubuntu
  22.04, Debian 12, RHEL 9, Fedora 36+), no dependence on
  bleeding-edge stdlib features. The two C++23 APIs the design names
  are polyfilled and the call sites don't change.
- Build: CMake **3.25+** (`CMakeLists.txt:1`, `CMakePresets.json`).
  `FILE_SET HEADERS` needs 3.23.
- **Compiler floor: g++-12.** This is the compiler the CI `engine-floor`
  job builds with (`CMakePresets.json` preset `floor`, Ubuntu 22.04).
- **Other compilers.** The two Ubuntu 24.04 CI jobs use the runner's
  default `c++`; `ci.yml` does not pin it, so its version is
  unverified. No CI job builds with clang. `clang++` 14+ with
  libstdc++-12+ is expected to work and is not tested. Newer
  toolchains are expected to work.

---

## Kernel requirements

| Feature                                  | Kernel | Detect via                                  | Planned user (none built)        |
|------------------------------------------|--------|---------------------------------------------|----------------------------------|
| Basic `io_uring` correctness             | 5.10+  | `io_uring_queue_init` returns ≥ 0           | everything                       |
| `io_uring_register_buffers` (fixed bufs) | 5.7+   | `io_uring_register_buffers()` returns ≥ 0   | reactor recv/send fast path      |
| `IOSQE_ASYNC`, `IOSQE_LINK`              | 5.7+   | implied by 5.10+ baseline                   | linked SQE chains                |
| `IORING_OP_ACCEPT`                       | 5.5+   | `io_uring_get_probe()` opcode bit           | listener                         |
| Multishot accept flag                    | 5.19+  | trial-submit with `IORING_ACCEPT_MULTISHOT`, expect not `-EINVAL` | listener |
| `IOSQE_BUFFER_SELECT` / classic provided buffers | 5.7+ | trial-submit; check CQE not `-EOPNOTSUPP` | recv ring buffers (legacy path) |
| Provided-buffer ring (`io_uring_register_buf_ring`) | 5.19+ | `io_uring_get_probe()` for `IORING_REGISTER_PBUF_RING` | recv ring buffers (preferred path) |
| `IORING_RECV_MULTISHOT`                  | 6.0+   | trial-submit with the flag                  | recv hot path                    |
| `IORING_OP_MSG_RING`                     | 5.18+  | `io_uring_get_probe()` opcode bit           | cross-thread wakeup              |
| `io_uring_prep_cancel_all`               | 6.0+   | `io_uring_get_probe()` opcode bit           | shutdown fast path (optional)    |

**Kernel floors.** There are two, for two different things:

- **Engine primitives: 5.19.** This is what `scripts/kernel-probe.sh`
  checks (`MIN_KERNEL_MAJOR=5`, `MIN_KERNEL_MINOR=19`). The script
  reports `NOT SATISFIED` below it. Nothing refuses to run: the
  primitives themselves make no io_uring call, and CI does not run the
  probe.
- **`server-uring` data path: 6.0 minimum, 6.6 tested.** The planned
  stage B data path uses multishot recv and a provided-buffer ring
  (`IORING_RECV_MULTISHOT`, 6.0+), per
  [`../../design-notes/2026-08-21-phase2-architecture-pass.md`](../../design-notes/2026-08-21-phase2-architecture-pass.md)
  and
  [`../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md).
  The tested box runs 6.6. The data path is not built.

The table below lists what each feature needs; no code in the repo uses
any of them except basic `io_uring_queue_init`, `IORING_OP_ACCEPT`,
`IORING_OP_RECV` and `IORING_OP_SEND` in the echo smoke test.

### Three-layer feature detection (planned, not built)

`IORING_FEAT_*` bits alone are **not sufficient** to verify the
features this project uses. They cover io_uring infrastructure
(fast-poll, native-workers, single-mmap), not opcode availability or
per-op flag support. The startup probe must run all three of:

1. **`io_uring_params.features`** (set by `io_uring_queue_init_params`)
   — for `IORING_FEAT_FAST_POLL`, `_NATIVE_WORKERS`, `_RSRC_TAGS`,
   `_CQE_SKIP`, `_LINKED_FILE`.
2. **`io_uring_get_probe()`** — returns a bitmap of supported
   `IORING_OP_*` values. Required for opcode availability
   (`OP_ACCEPT`, `OP_RECV`, `OP_MSG_RING`, `REGISTER_PBUF_RING`, etc.).
3. **Trial-submit** — for per-op flags that aren't reflected in
   either surface above (`IORING_ACCEPT_MULTISHOT`,
   `IORING_RECV_MULTISHOT`, `IOSQE_BUFFER_SELECT`). Submit one SQE
   with the flag against a non-blocking fixture and check whether
   the CQE returns `-EINVAL` / `-EOPNOTSUPP`.

The plan is to build the result cache once at startup and consult it on
the hot path with no further syscalls. No such probe or cache exists.

### `scripts/kernel-probe.sh` — current and target shape

**Current (bash-first):** prints kernel version,
`/proc/sys/kernel/io_uring_disabled`, `RLIMIT_MEMLOCK`,
`RLIMIT_NOFILE`, `pkg-config --modversion liburing`, enforces the
liburing floor (`2.5+`), and runs a real `io_uring_queue_init` probe
that reports decoded errno on failure. In constrained environments,
policy/runtime blocks are reported as `DEGRADED` by default, and
`--strict` upgrades them to hard failure for CI gating. No opcode
probing; no trial-submit. Sufficient as a contributor sanity check on
a fresh box.

**Planned, not built:** the same header, plus a
C-level probe that calls `io_uring_queue_init_params`,
`io_uring_get_probe`, and submits trial SQEs for the per-op flags.
Below is what the planned output looks like. Current output is a
subset of this.

```
$ scripts/kernel-probe.sh
kernel:                6.6.114
io_uring_disabled:     0
liburing-dev:          2.5

io_uring_queue_init:   ok
io_uring_params.features:
  IORING_FEAT_FAST_POLL                ✓
  IORING_FEAT_NATIVE_WORKERS           ✓
  IORING_FEAT_RSRC_TAGS                ✓
  IORING_FEAT_CQE_SKIP                 ✓
  IORING_FEAT_LINKED_FILE              ✓

io_uring_get_probe (opcodes):
  IORING_OP_ACCEPT                     ✓
  IORING_OP_RECV                       ✓
  IORING_OP_SEND                       ✓
  IORING_OP_MSG_RING                   ✓
  IORING_REGISTER_PBUF_RING            ✓
  IORING_OP_ASYNC_CANCEL               ✓
  IORING_OP_ASYNC_CANCEL_ALL           ✓ (kernel 6.0+ optional)

trial-submit (per-op flags):
  IORING_ACCEPT_MULTISHOT              ✓
  IORING_RECV_MULTISHOT                ✓ (kernel 6.0+ optional)
  IOSQE_BUFFER_SELECT                  ✓

Project requirements (kernel 5.19+ baseline): SATISFIED
Optional (multishot recv 6.0+):                SATISFIED
```

**WSL2:** WSL2 kernel version varies by Windows release and
`wsl --update` cadence — historical defaults run from 5.10 to 6.6+.
Always run `uname -r` and `scripts/kernel-probe.sh` on each
contributor machine; do not assume a fixed WSL2 baseline. Suitable
for development and correctness testing. Performance benchmarking
belongs on bare metal or a cloud VM (EC2 `c7i`, GCP `c3`).

---

## Dependencies

All floors and tags are set in `cmake/deps.cmake:15-21`; that file is
the single owner of the numbers below.

| Dep | Floor | Tag fetched below floor | Resolution |
|---|---|---|---|
| `liburing` | 2.5 | `liburing-2.5` | `pkg-config`, else `ExternalProject` autotools build |
| `{fmt}` | 10 | `10.2.1` | `find_package(fmt 10 CONFIG)`, else `FetchContent` |
| `Catch2` (tests) | 3.4.0 | `v3.4.0` | `find_package(Catch2 3.4.0 CONFIG)`, else `FetchContent` |
| `tl::expected` | none | `v1.1.0` | always `FetchContent` |
| `pthreads` | system | — | `find_package(Threads REQUIRED)` → `Threads::Threads` (`-pthread` on compile and link) |

Developer tools installed by `scripts/setup.sh` but **not run by CI**:

| Tool | Config in tree | State |
|---|---|---|
| `clang-tidy` | `.clang-tidy` | not run anywhere; see [`04-coding-style.md`](04-coding-style.md) § "Naming" for where its naming options disagree with the rule |
| `clang-format` | `.clang-format` | not enforced |
| `cppcheck` | none | not run |
| `valgrind`, `gdb` | none | manual triage |

There is no benchmark directory and no `nanobench` dependency.

One header-only dependency, `tl::expected`, comes from upstream. No
`vcpkg`, no `conan`: `find_package` or `FetchContent` only. The point of
the project is to demonstrate Linux systems programming, not a build
orchestrator.

---

## Repository layout

The tree as built (`find engine-uring -type f`, 2026-10-15), without the
per-unit docs, which [`INDEX.md`](INDEX.md) lists:

```
engine-uring/
├── CMakeLists.txt             library target, FILE_SET allowlist, install/export
├── CMakePresets.json          default, tsan, release, floor
├── Makefile                   thin wrapper over the presets
├── cmake/
│   ├── compiler-warnings.cmake
│   ├── deps.cmake             single canonical dep list
│   ├── deps-pins.env.in       configure_file → build/<preset>/deps-pins.env
│   └── iouring_netConfig.cmake.in
├── src/                       headers and sources together; no include/
│   ├── types.h  check.h  _placeholder.cpp
│   ├── error/        expected.h
│   ├── sync/         atomic.h  mutex.h
│   ├── sds/          ring_buffer.h  pipe.h  static_vector.h
│   │                 malloc_vector.h  cstr_hash_map.h
│   ├── memory/       packet_pool.h  packet_pool.cpp
│   ├── runtime/      thread.h
│   └── diagnostic/   profiler_scope.h  profiler_scope.cpp
├── tests/                     one executable, iouring_net-test
│   ├── smoke_test.cpp
│   ├── sync/  sds/  memory/  runtime/  diagnostic/   one *_test.cpp per tested unit
│   └── net/          echo_smoke_test.cpp   (the only io_uring code here)
├── examples/hello/            smallest consumer of iouring_net::iouring_net
├── doc/                       guides 00–08, INDEX, TEMPLATE, README, and
│                              one doc per unit mirroring src/
├── scripts/
│   ├── setup.sh               distro-aware one-shot install
│   ├── kernel-probe.sh        bash probe; enforces the 5.19 kernel floor
│   └── emit-snapshot.sh       writes version-snapshot.txt
├── .devcontainer/             Dockerfile + devcontainer.json
├── .github/workflows/floor.yml   inert (see 07)
└── .clang-format  .clang-tidy  .clangd  .editorconfig  .gitignore
```

`.github/workflows/floor.yml` does not run. GitHub reads workflows only
from the repository root, so the floor job now lives in the root
`.github/workflows/ci.yml` as `engine-floor` (`ci.yml:9-13`). See
[`07-ci-and-reproducibility.md`](07-ci-and-reproducibility.md).

Headers and sources sit together under `src/<category>/`. There is no
separate `include/` directory. The target adds `src/` to its include
path (`CMakeLists.txt:59-61`), so in-tree code includes by path from
`src/`:

```cpp
#include "sds/ring_buffer.h"
#include "sync/mutex.h"
```

Three headers still include their neighbours by relative path
(`sds/ring_buffer.h`, `sds/pipe.h`, `sds/static_vector.h`). The rule is
in [`04-coding-style.md`](04-coding-style.md) § "Include paths".

**Install layout.** Only the headers listed in the `FILE_SET`
allowlist (`CMakeLists.txt:40-58`) are installed, to
`<prefix>/include/iouring_net/<category>/<name>.h`. The installed
target puts `<prefix>/include/iouring_net` on the consumer's include
path, so consumers write the same `"sds/ring_buffer.h"` form with no
`iouring_net/` prefix, as `server-uring` does. Details are in
[`05-cmake.md`](05-cmake.md) § "Install layout".

**Folder vs. namespace.** Folders organize source files by *function*
(`sds/`, `sync/`, and so on), not by namespace. `lnx::` holds the
POSIX/Linux and compiler-builtin wrappers, `sds::` the data structures,
`mem::` the packet pool, `profiler::` the profiler. The scalar aliases,
the `expected` aliases and the `LNX_*` macros are at global scope. See
[`04-coding-style.md`](04-coding-style.md) for the full rules.

---

## Open build questions

1. **Single TU vs. per-class TU.** The reference repos use header-only
   with `#pragma once` and few `.cpp` files. Today two units have a
   `.cpp` (`packet_pool`, `profiler_scope`); the rest are header-only.
2. **Static vs. shared default.** The library is static
   (`add_library(iouring_net STATIC ...)`). A shared variant can be
   added later if a consumer needs it.
3. **Module support (C++20 modules).** Skipped for v1. Toolchain
   support is uneven (clang's `import std` lands in different versions
   per distro). Revisit when GCC 14 and Clang 17 are baseline.
