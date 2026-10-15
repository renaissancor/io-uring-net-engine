# 04 — Coding style

Project-wide conventions: namespace, naming, file layout, and hot-path
rules. Reference document; consult before adding any new file.

---

## Namespace

**Top-level namespaces are flat — there is no umbrella namespace.**
Symbols are grouped by *role*, not by project name. What exists today:

```cpp
namespace lnx      { ... }   // OS and compiler primitives      (engine-uring)
namespace sds      { ... }   // generic data structures         (engine-uring)
namespace mem      { ... }   // memory pools                    (engine-uring)
namespace profiler { ... }   // the one built diagnostic        (engine-uring)
namespace app      { ... }   // domain / runtime                (server-uring only)
```

`types.h` (`u08` … `u64`, `i08` … `i64`, `byte`, `usize`, `isize`,
`uptr`, `iptr`), the `expected` / `unexpected` aliases in
`src/error/expected.h`, and the `LNX_TRAP` / `LNX_CHECK` macros in
`src/check.h` are at global scope.

There is no `iouring_net::` umbrella (rejected 2026-05-23 — short call
sites, no ceremony). Consumers write `lnx::mutex`, `sds::ring_buffer`,
`mem::packet_pool` directly.

### `lnx::` — OS primitives

Brand for code that directly wraps Linux/POSIX APIs (`pthread_*`,
`__atomic_*`, `eventfd`, `io_uring_*`, `clock_gettime`, etc.).

```cpp
namespace lnx {
    class mutex, shared_mutex;                         // src/sync/mutex.h
    class lock_guard, unique_lock, shared_lock_guard, exclusive_lock_guard;
    class atomic32, atomic64, atomic_ptr;              // src/sync/atomic.h
    template <typename T> struct cache_aligned;
    inline constexpr std::size_t CACHE_LINE_SIZE;
    void memory_barrier();
    class thread;                                      // src/runtime/thread.h
    namespace this_thread { yield, sleep_for_ns, id, kernel_tid }
    // planned, not built: file, socket, eventfd, timerfd, signalfd,
    //                     clock, mmap_region
}
```

### `sds::` — Specialized Data Structures

Generic data structures, treated as an independent personal library.
No coupling to io_uring, networking, or any domain concept.

```cpp
namespace sds {
    struct ring_sync { struct single; struct spsc; };
    template <usize N, typename Sync = ring_sync::spsc> class ring_buffer;
    template <usize N> using pipe = ring_buffer<N, ring_sync::spsc>;
    template <typename T, usize N> class static_vector;
    template <typename T> class malloc_vector;
    template <typename V> class cstr_hash_map;
    // planned, not built: indexed_heap, serial_buffer
}
```

### `mem::` — Memory pools

Allocator and pool subsystems.

```cpp
namespace mem {
    class packet_pool;                           // TLS singleton, mmap-backed
    // planned, not built: template<typename T> class object_pool;
}
```

### `app::` — Domain / runtime (in `server-uring`)

`app::` does not exist in this library. It is `server-uring`'s namespace
for its runtime types: `acceptor_ctl`, `acceptor_engine`, `worker_ctl`,
`worker_engine`, `thread_ctl`, `session_table`, `session_record`,
`config`, the mesh message structs, and the `thread_role` /
`session_state` enums. See
[`../../server-uring/doc/INDEX.md`](../../server-uring/doc/INDEX.md).
Engine code never names `app::`.

### Top-level diagnostic subsystems

A diagnostic subsystem sits at top level, grouped around a `manager`
singleton plus helper types. One is built:

```cpp
namespace profiler { enum class time_unit; struct record;
                     struct summary_data; class manager; class scope; }
```

Planned, not built, under the same rule: `leak_tracker::`,
`deadlock_profiler::`, `guard_overflow::`, `log::`. Their specs are in
[`../../design-notes/unbuilt-specs-2026-05/`](../../design-notes/unbuilt-specs-2026-05/).

Folder layout (`src/diagnostic/`) groups them on disk; the namespace
tree doesn't need to. Whether to introduce a `diag::` parent for the
diagnostic family is deferred — revisit when the full diagnostic set
is in view.

### Sub-namespaces — when to nest

Nest only for **genuine taxonomy**, not "files in the same folder."
No subsystems are nested today. The bar is high — prefer a top-level
namespace over nesting unless the nested subsystem is tightly coupled
to its parent.

### Internal vs public spelling

External consumers always write the fully qualified name:
`lnx::mutex`, `sds::ring_buffer`, `mem::packet_pool`. A `.cpp` file
may `using namespace ...;` for brevity, **never** a header.

### Folder is independent of namespace

`src/sync/` houses both `lnx::mutex` (raw API) and `lnx::atomic*`
(both wrap POSIX/builtin primitives). `src/diagnostic/` houses
the `profiler::` namespace, and would house the planned diagnostic
namespaces. Folders organize *function*;
namespaces organize *API tier and contract*. They are intentionally
orthogonal.

### CMake target name

The CMake export target remains `iouring_net::iouring_net`. It no
longer matches the directory name (`engine-uring/`), and deliberately
so: the target name is the installed package's public identity, which
`find_package(iouring_net)` in a consumer depends on, while the
directory name is this monorepo's internal layout. Renaming the target
to follow a directory rename would break every consumer to fix
nothing. This is independent of the C++
namespace tree — CMake target naming and C++ namespacing don't have
to match. cf. Boost (`Boost::boost` CMake → `boost::` C++).

---

## Naming

| Kind | Convention | Example |
|---|---|---|
| Class / struct | `snake_case` | `ring_buffer`, `packet_pool`, `static_vector` |
| Method / free function | `snake_case` | `enqueue`, `enqueue2`, `compare_exchange` |
| Private member | `_snake_case` | `_buffer`, `_capacity`, `_head` |
| Public member | `snake_case` | `count`, `next` |
| Local variable | `snake_case` | `bytes_read`, `new_capacity` |
| `static constexpr` constant | `SCREAMING_SNAKE_CASE` | `MAX_SEGMENT_SIZE`, `BUFFER_CAPACITY` |
| Namespace | `lowercase` | `lnx`, `sds`, `mem`, `profiler` |
| Template parameter | `PascalCase`, single letter when generic | `T`, `V`, `N`, `Sync`, `Args...` |
| Enum class value | `snake_case` | `time_unit::nanosec` |
| File name | `snake_case.h` / `.cpp` | `ring_buffer.h`, `packet_pool.cpp` |
| Macro (rare; avoid) | `LNX_SCREAMING_SNAKE` | `LNX_CHECK(cond)`, `LNX_TRAP()` |

**The code and `.clang-tidy` do not follow two rows of this table
today; the author decides.**

- *Private member.* Leading underscore (`_value`) in 8 engine files
  (`atomic.h`, `mutex.h`, `thread.h`, `malloc_vector.h`,
  `static_vector.h`, `packet_pool.{h,cpp}`, `profiler_scope.h`; about 28
  declarations) and in all of `server-uring/src`. Trailing underscore
  (`size_`) in 2 engine files: `cstr_hash_map.h` (13 declarations) and
  `ring_buffer.h` (2: `sync_`, `buffer_`). `.clang-tidy:40-41` sets
  `PrivateMemberSuffix: _` and `ProtectedMemberSuffix: _`, the trailing
  form.
- *`static constexpr` constant.* `SCREAMING_SNAKE_CASE` in 2 engine
  names (`CACHE_LINE_SIZE`, `ring_buffer`'s `MASK`). `k_snake_case` in 9
  engine names (all in `packet_pool.cpp`) and all 8 in `server-uring/src`
  (`k_worker_count`, `k_session_capacity`, …). `kCamel` in 1
  (`cstr_hash_map`'s `kLoadFactor`). `.clang-tidy:42` sets
  `ConstantCase: lower_case`.

`clang-tidy` is not run by CI, so neither mismatch fails a build.

Header guard: `#pragma once` only. The rule for the next line is a
single-line `// <filename>.h` comment, matching the `WindowsLibrary`
headers. Today 11 of 13 headers have one, in two forms: bare name
(`// thread.h`, 8 headers) and path from `src/` (`// sds/ring_buffer.h`,
3 headers). `sds/cstr_hash_map.h` and `error/expected.h` have none.

**No PascalCase.** POSIX, glibc, the Linux kernel, `liburing`, and `std::`
are all snake_case; matching that keeps `lnx::mutex` and
`io_uring_submit()` legible side by side. CUDA is the documented
exception in the C++ ecosystem; this project does not ship CUDA.

---

## File and folder layout

Headers and sources sit together under `src/<category>/`. There is no
separate `include/` directory. The tree as built is in
[`02-build-and-toolchain.md`](02-build-and-toolchain.md) § "Repository
layout"; it is not repeated here.

Two kinds of documentation live in `doc/`:
- **Guides** — the numbered files `00`–`08`, indexed by
  [`README.md`](README.md), which also explains the numbering.
- **Unit docs** — one `doc/<category>/<name>.md` per source unit,
  describing the built unit. The map is [`INDEX.md`](INDEX.md); the shape
  is [`TEMPLATE.md`](TEMPLATE.md).

### Include paths

Rule: include project headers by their path from `src/`:

```cpp
#include "sds/ring_buffer.h"
#include "memory/packet_pool.h"
```

The CMake target adds `src/` to its include directories, and the
installed target adds `<prefix>/include/iouring_net`, so the same
spelling works in-tree and for consumers. This is the majority form:
8 of the 14 project includes in `src/`, every include in `tests/` and
`examples/`, and every engine include in `server-uring/src`. The
exceptions are relative includes in three headers:
`sds/ring_buffer.h` (`"../sync/atomic.h"`, `"../types.h"`),
`sds/pipe.h` (`"ring_buffer.h"`, `"../types.h"`) and
`sds/static_vector.h` (`"../check.h"`, `"../types.h"`).

---

## Hot-path conventions

The hot path is per-connection recv/send dispatch. Everything else is
"warm" (per-connect/disconnect) or "cold" (setup, teardown, configuration).

**Layout and aliasing**
- `alignas(64)` on shared atomic state to prevent false sharing on
  x86_64. Matches `WinAtomic.h:8`.
- `volatile` is never a substitute for memory-order semantics. The
  atomic wrappers keep plain storage (`atomic32::_value` is `int32_t`)
  and get ordering from the `__atomic_*` builtins.

### Error model

What the code does today:

- Hot-path methods are `noexcept`.
- **Programming errors trap.** `LNX_CHECK(cond)` is always on, in debug
  and release, and traps through `LNX_TRAP()` ([`check.md`](check.md)).
  Project code does not throw. One known exception to the macro rule:
  `src/diagnostic/profiler_scope.cpp` still uses `<cassert>` `assert`
  (lines 49, 65, 199, 207).
- **Exceptions are not used for control flow, and they are not compiled
  out.** No target passes `-fno-exceptions`. A `new` that fails inside a
  `noexcept` function terminates.
- **I/O failure: `expected<T, std::error_code>` is the documented plan,
  and nothing returns it yet.** The alias exists
  ([`error/expected.md`](error/expected.md)); no function in `src/` or
  `server-uring/src` returns an `expected`. When one does, `std::error_code`
  is the `E`. That is the one permitted use of `std::error_code`.
- "If `bad_alloc`, terminate" is acceptable for primitive containers;
  call it out in a comment on the constructor that allocates.

**Project type aliases.** `src/error/expected.h` re-exports the
polyfills as bare names so call sites stay future-proof:

```cpp
// src/error/expected.h
#pragma once
#include <tl/expected.hpp>

template <class T, class E>
using expected = tl::expected<T, E>;

template <class E>
using unexpected = tl::unexpected<E>;
```

When C++23 / libstdc++-15+ is the floor, the body becomes a `using`
declaration over `std::expected` / `std::unexpected` and no call site
changes. Always write `expected` / `unexpected` in headers and source —
never `tl::expected` or `std::expected` directly.

**Allocation**
- No hidden allocations on the hot path. Per-connection state goes
  through `mem::` pools (`mem::packet_pool` today; future
  `mem::object_pool`).
- Planned, not built: `leak_tracker::manager` would intercept `new` /
  `delete` in debug builds, with its storage in `malloc_vector` to avoid
  recursive allocation. Nothing intercepts them today. If it lands, code
  reachable from `operator new` must not itself call `new`.

**Construction**
- Rule of 5 always explicit. Copy and move are `= delete` unless
  ownership is clearly defined.
- Singletons use a private constructor + `static instance()` accessor
  (matches `Profiler::Manager`, `NewTracer::Manager` patterns).

**Inlining** (rule not followed today)
- The rule: header-only methods get `inline` explicitly even when
  defined in-class (matches the `RingBuffer.h` / `SerialBuffer.h` style
  of the reference repos; redundant by language rule).
- The code: `sync/atomic.h`, `sync/mutex.h`, `runtime/thread.h` and
  `check.h` write `inline`. The other nine headers, including
  `sds/ring_buffer.h`, do not. The author decides whether to keep the
  rule.
- Source-file methods do not get `inline` unless they are header-defined
  templates.

---

## C++ standard

- **C++20. Locked.** The code uses no C++20 library facility by name
  today. `std::jthread` and `std::stop_token` are banned below (threads
  are `lnx::thread`). Floors are in
  [`02-build-and-toolchain.md`](02-build-and-toolchain.md).
- **`<format>` is not part of the baseline.** libstdc++-12 (the floor)
  ships an incomplete `std::format`. All formatted output goes through
  `{fmt}` (`fmt::format`, `fmt::print`, `fmt::println`).
- **No C++23.** Two C++23-shaped APIs the design uses are provided by
  vendored polyfills:
  - `expected<T, E>` — `tl::expected` (Sy Brand, header-only).
  - `print` / `println` — `{fmt}` (`fmt::print`, `fmt::println`).
  Both are drop-in API-compatible with the C++23 stdlib equivalents,
  so a future migration to `std::expected` / `std::print` is a typedef
  swap.

## `std::` namespace policy

**Goal: nearly not using STL.** The project prefers self-rolled or
POSIX-direct equivalents wherever it matters. A small set of `std::`
types is permitted because they're essentially aliases or compile-time
constructs that don't drag in allocator/exception machinery.

### Permitted `std::` usage

| Category | Examples | Why OK |
|---|---|---|
| Type traits | `std::is_trivially_copyable_v`, `std::is_standard_layout_v`, `std::declval`, `std::remove_cv_t` | Compile-time only; zero runtime cost; no allocator |
| Typedef aliases | `std::size_t`, `std::byte`, `std::uint8_t`, `std::int32_t`, `std::uint64_t`, `std::ptrdiff_t`, `std::nullptr_t` | Aliases for `<cstdint>` / `<cstddef>` types — same machine code |
| C-library funcs | `std::memcpy`, `std::memset`, `std::memmove`, `std::memcmp`, `std::malloc`, `std::aligned_alloc`, `std::free` | C ABI; no allocator, no exceptions, no hidden state |
| Utility | `std::move`, `std::forward`, `std::pair` (as an iterator `value_type` in `cstr_hash_map.h:99`), `std::launder`, `std::numeric_limits` | Compile-time or trivial; no allocator |
| Iterator tags | `std::forward_iterator_tag`, `std::random_access_iterator_tag` | Empty tag types for `<iterator>` interop |
| View types | `std::span<T>`, `std::string_view` | Pointer + length; no allocation; no exceptions |
| `<bit>` helpers | `std::countr_zero`, `std::popcount`, `std::bit_cast`, `std::has_single_bit` | Compile to single instructions; no runtime cost |

### Banned `std::` usage

| Category | Banned | Replacement |
|---|---|---|
| Owning containers | `std::vector`, `std::string`, `std::array`(*), `std::map`, `std::unordered_map`, `std::list`, `std::deque`, `std::set`, `std::queue` | `sds::malloc_vector`, `sds::cstr_hash_map`, `sds::indexed_heap`, project-rolled. Raw `T arr[N]` + size for fixed-cap collections |
| Smart pointers | `std::unique_ptr`, `std::shared_ptr`, `std::weak_ptr` | Manual `new`/`delete` with `LNX_CHECK` invariants, or arena-backed allocation. Architecture v1 avoids `shared_ptr` entirely |
| Callables | `std::function`, `std::bind` | Function pointers, template parameters, or call-site lambdas |
| Sync primitives | `std::mutex`, `std::shared_mutex`, `std::atomic<T>`, `std::thread`, `std::jthread`, `std::condition_variable`, `std::latch`, `std::barrier` | `lnx::mutex`, `lnx::shared_mutex`, `lnx::atomic_*`, `lnx::thread` (`src/sync/`, `src/runtime/thread.h`) |
| Error / fatal | `std::abort`, `std::terminate`, `std::system_error`, `std::exception`, all of `<stdexcept>`, `<cassert>` | `LNX_TRAP()` / `LNX_CHECK` for fatals; `expected<T, E>` for recoverable errors. `std::error_code` is allowed only as the `E` of `expected` (see § "Error model"). |
| Streams | `std::cout`, `std::cerr`, `std::cin`, `std::ostream`, `std::ifstream` | `fmt::print` / `fmt::println` for stdout/stderr; raw `read()` / `write()` or `fopen` / `fwrite` for files |
| Format | `std::format`, `std::print`, `std::println` | `fmt::format` / `fmt::print` / `fmt::println` (`{fmt}` is in the toolchain) |

*`std::array<T, N>` is a borderline case; banned for stylistic consistency
with the rest of the policy (project prefers raw `T arr[N]` + a
compile-time `N` constant). Not a hard ban — flag if a reason arises to
revisit.

**Why this rule.** `std::` containers couple the codebase to libstdc++'s
allocator/exception model. `std::mutex::lock()` is specified to throw
`std::system_error` — a `noexcept` wrapper around it is either a lie or
forced to break its WinAPI-port contract. `std::vector::push_back` can
throw `std::bad_alloc`. Every owning std:: container internally calls
`operator new`. None of this is compatible with the project's
no-exceptions floor.

**Known violations in shipped code.** `src/diagnostic/profiler_scope.cpp`
uses `std::ofstream` and `std::string` (lines 128, 154, 178) for its
`save_*` file output, and `assert` (see § "Error model"). Sync-primitive scope was decided 2026-05-15
(commit `73098157`); extended project-wide 2026-05-19.

### Tests are exempt, on purpose

The table above governs shipped code. Test code may use anything in
`std::`, and the reason is not convenience — **the STL is the oracle.**
`sds::ring_buffer` is checked against a `std::deque` reference model,
`sds::cstr_hash_map` against `std::unordered_map`. A property test whose
oracle is written with the same primitive it is testing proves that the
primitive agrees with itself.

The same licence covers the harness: `std::thread` and `std::atomic` are
fine for driving a concurrency test, including one whose subject is
`lnx::thread` or `lnx::atomic_*`. Anything that is part of the *claim*
under test must of course be the project's own.

This was left undecided by
[`../../design-notes/2026-08-21-architecture-review.md`](../../design-notes/2026-08-21-architecture-review.md)
item 6, which noticed `tests/sds/ring_buffer_test.cpp` using `std::thread`
while `tests/runtime/thread_test.cpp` uses `lnx::thread`. Both are correct
under this rule, and neither needs changing.

---

## What this project does NOT do

- PascalCase identifiers
- `#ifdef _WIN32` shims, `#pragma comment(lib, ...)`, or other
  Windows-isms
- Hungarian notation, `m_`, `g_` — private members use a leading
  underscore (`_buffer`); globals are avoided in favor of singleton
  accessors
- Header-only "include this and you get everything" master headers —
  each TU includes only what it uses

---

## Review checklist (before merging a new file)

- [ ] Symbols placed per namespace tier — `lnx::` for OS primitive
      wrappers; `sds::` for generic data structures; `mem::` for memory
      pools; a top-level namespace per diagnostic subsystem
      (`profiler::` today). `app::` belongs to `server-uring`.
- [ ] Class, method, member names are `snake_case` (members `_snake_case`)
- [ ] `static constexpr` constants are `SCREAMING_SNAKE_CASE`
- [ ] Hot-path methods are `noexcept`
- [ ] Rule of 5 explicit (`= delete` or implemented)
- [ ] `#pragma once` at top; first non-blank line is a `// <filename>.h`
      comment
- [ ] Header and source live in the same `src/<category>/` directory
- [ ] Includes use the path from `src/` (§ "Include paths")
- [ ] Peer unit doc exists at `doc/<category>/<name>.md` and is listed in
      [`INDEX.md`](INDEX.md)
