# 05 — CMake

How CMake is configured: target shape, warning set, sanitizer presets,
and the canonical `cmake/deps.cmake` dependency-resolution pattern.

For the *what* (language standard, kernel requirements, deps versions),
see [`02-build-and-toolchain.md`](02-build-and-toolchain.md), which owns
the floors. For the *how* of installing on a fresh
box, see `06-system-setup.md`.

---

## Target shape

- One `add_library(iouring_net STATIC ...)` target
  (`CMakeLists.txt:26-29`), one test executable `iouring_net-test`
  (`tests/CMakeLists.txt`, all eleven test files), and one example,
  `iouring_net-hello`. **Do not** create one library per layer — keeps
  ABI surface visible and preserves single-include consumer ergonomics.
- `catch_discover_tests(... DISCOVERY_MODE PRE_TEST)` registers each
  Catch2 `TEST_CASE` as its own CTest test, so `ctest` lists 96 tests
  from the one binary.
- Language standard expressed via:
  `target_compile_features(iouring_net PUBLIC cxx_std_20)`.

---

## Warning set

Lives in `cmake/compiler-warnings.cmake`, applied `PRIVATE` to the
three project targets (`iouring_net`, `iouring_net-test`,
`iouring_net-hello`) via `iouring_net_apply_warnings`:

```
-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
-Wcast-align -Woverloaded-virtual -Wnull-dereference
-Wdouble-promotion -Wformat=2 -Wimplicit-fallthrough
```

Ratcheted in. `-Werror`, `-Wconversion`, and `-Wsign-conversion` are
explicitly deferred at v0 and enabled per-subsystem as code matures.

---

## Presets (`CMakePresets.json`)

Configure presets (each has a build preset of the same name):

| Preset | `CMAKE_BUILD_TYPE` | Compiler / linker | Sanitizer | Binary dir |
|---|---|---|---|---|
| `default` | Debug | system default | ASan + UBSan | `build/default` |
| `tsan` | RelWithDebInfo | system default | TSan | `build/tsan` |
| `release` | Release | system default, `-fuse-ld=lld` | none | `build/release` |
| `floor` | Debug | `g++-12` | ASan + UBSan | `build/floor` |

The optimisation level comes from CMake's defaults for the build type
(`-O3 -DNDEBUG` for Release, `-O2 -g -DNDEBUG` for RelWithDebInfo on
gcc and clang). The presets do not set `-O` flags. The `release`
preset's display name says "-O2"; that label is wrong.

Test presets:

| Test preset | Configure preset | Environment |
|---|---|---|
| `default` | `default` | `LSAN_OPTIONS=detect_leaks=0` (stable in ptrace/sandboxed environments) |
| `default-lsan` | `default` | LeakSanitizer on (where ptrace works) |
| `default-no-lsan` | `default` | same as `default`; kept for older commands |
| `tsan` | `tsan` | none; run under `setarch "$(uname -m)" -R` on Ubuntu 24.04 (see `08-test-strategy.md`) |
| `release` | `release` | none |
| `floor` | `floor` | none |

CI uses only the `floor` preset. The other CI jobs configure with plain
`-DCMAKE_BUILD_TYPE` flags, not presets (see
[`07-ci-and-reproducibility.md`](07-ci-and-reproducibility.md)).

ASan and TSan **cannot** combine in the same binary, which is why TSan
is its own preset and its own CI job.

---

## Dependency resolution (`cmake/deps.cmake`)

`find_package(... CONFIG QUIET)` is a fast-path optimization, not a
contract. A single `cmake/deps.cmake` owns version floors and tag pins;
`FetchContent` blocks are always present and locked to git tags.
**`master` / `main` references are not permitted.**

`liburing` is autotools, not CMake — `FetchContent_MakeAvailable` will
not work. Use `ExternalProject_Add` to run `configure && make`, then
expose an `IMPORTED` target.

`cmake/deps.cmake` is the reference; read it rather than a copy. Its
shape, per dependency:

| Dep | Fast path | Fallback | Lines |
|---|---|---|---|
| `liburing` | `pkg_check_modules(LIBURING IMPORTED_TARGET GLOBAL liburing>=2.5)` | `ExternalProject_Add(liburing_ep ...)`, autotools `configure && make`, exposed as `IMPORTED` `liburing::uring` | `:26-52` |
| `{fmt}` | `find_package(fmt 10 CONFIG QUIET)` | `FetchContent` tag `10.2.1` | `:57-67` |
| `Catch2` | `find_package(Catch2 3.4.0 CONFIG QUIET)` | `FetchContent` tag `v3.4.0`, then `extras/` appended to `CMAKE_MODULE_PATH` for `include(Catch)` | `:74-86` |
| `tl::expected` | none | always `FetchContent` tag `v1.1.0`, `EXPECTED_BUILD_TESTS OFF` | `:91-97` |

The Catch2 lines, since older copies of this guide had them wrong:

```cmake
find_package(Catch2 ${CATCH2_FLOOR} CONFIG QUIET)   # CATCH2_FLOOR = 3.4.0
if(Catch2_FOUND)
  message(STATUS "deps: Catch2 ${Catch2_VERSION} via find_package")
else()
  FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        ${CATCH2_TAG}                     # v3.4.0
    GIT_SHALLOW    TRUE)
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
endif()
```

At the end, `configure_file` writes the four tags into a sourceable
pins file in the build directory (`deps.cmake:102-104`) for
`scripts/emit-snapshot.sh`.

---

## Project type aliases

The project surface uses `expected<T, E>` (not `std::expected` / not
`tl::expected`). The alias header `src/error/expected.h` re-exports the
polyfill — see `04-coding-style.md` § "Project type aliases" for the
binding declaration.

---

## Install layout

`cmake --install` writes:

- `lib/libiouring_net.a`
- the headers in the `FILE_SET iouring_net_public_headers` allowlist
  (`CMakeLists.txt:40-58`), to `<prefix>/include/iouring_net/`,
  keeping their path under `src/`. It is an explicit list, not a glob:
  13 headers, including `src/sync/mutex.h`, which was missing from the
  list until 2026-10-15. A header not on the list is not installed, even
  if it sits in `src/`. The CI `engine-and-server` job fails when a
  header `server-uring` needs is missing.
- `iouring_netTargets.cmake`, `iouring_netConfig.cmake` and
  `iouring_netConfigVersion.cmake` (`SameMajorVersion`), to
  `<prefix>/lib/cmake/iouring_net/`

The installed target's include directory is
`<prefix>/include/iouring_net` (`CMakeLists.txt:59-61`). Consumers
therefore include with no `iouring_net/` prefix, the same way in-tree
code does:

```cpp
#include "sds/ring_buffer.h"
```

Basic consume flow:

```cmake
find_package(iouring_net CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE iouring_net::iouring_net)
```

**What `iouring_netConfig.cmake` requires of the consumer**
(`cmake/iouring_netConfig.cmake.in`):

- `Threads`;
- `{fmt}` ≥ 10 as a CMake package (`find_dependency(fmt 10 CONFIG REQUIRED)`);
- `tl-expected` as a CMake package (`find_dependency(tl-expected CONFIG REQUIRED)`);
- `liburing` ≥ 2.5 through `pkg-config`, unless the consumer already
  defines `liburing::uring`; otherwise configuration stops with a
  fatal error.

How the CI prefix satisfies the `fmt` and `tl-expected` requirements
(system packages, or the fetched projects' own install rules running
under `cmake --install`) is unverified.

**Untested path.** When the build vendored liburing (system liburing
below 2.5, as on Ubuntu 22.04), `liburing::uring` is an `IMPORTED`
target pointing into the build tree, and the installed config still
looks for liburing through `pkg-config`. No CI job installs from a
vendored-liburing build: `engine-floor` (22.04) does not install, and
the jobs that install run on 24.04, which has liburing 2.5. Whether that
round trip works is unverified.

`examples/hello` links the in-tree target, through `BUILD_INTERFACE`,
so it does not exercise the install surface either.

No separate `include/` directory inside the source tree — see
[`02-build-and-toolchain.md`](02-build-and-toolchain.md) § "Repository
layout".

---

## No package manager

`find_package` and `FetchContent` only. No `vcpkg`, no `conan`. The
point of the project is to demonstrate Linux systems programming, not
a build orchestrator.
