# profiler_scope — RAII interval timing with per-thread, per-name aggregation

> **Status:** landed
> **Source:** `src/diagnostic/profiler_scope.{h,cpp}`
> **Namespace:** `profiler`
> **Depends:** `sds/cstr_hash_map`, `sds/malloc_vector`; `{fmt}` for output

## Purpose

Lightweight scope timing. A `profiler::scope` RAII guard records the
`CLOCK_MONOTONIC` interval between construction and destruction under a
named key. A per-thread `profiler::manager` singleton aggregates those
intervals and prints or exports them. Each thread has its own `manager`,
so recording takes no lock and uses no atomics. No code outside the tests
uses it today.

## API

```cpp
namespace profiler {

enum class time_unit : std::uint8_t { nanosec, microsec, millisec, sec };

struct record {
    std::uint64_t enter_ns = 0;
    std::uint64_t leave_ns = 0;
};

struct summary_data {
    std::uint64_t total_ns   = 0;
    std::uint64_t min_ns     = UINT64_MAX;   // default member value; summarize() sets 0 when empty
    std::uint64_t max_ns     = 0;
    std::size_t   call_count = 0;
};

using record_list = sds::malloc_vector<record>;

std::uint64_t now_ns() noexcept;             // CLOCK_MONOTONIC in nanoseconds

class manager {                              // per-thread singleton; non-copyable, non-movable
public:
    static manager& instance() noexcept;     // function-local thread_local

    void add(const char* scope_name, std::uint64_t enter_ns, std::uint64_t leave_ns) noexcept;
    summary_data summarize(const record_list& records) const noexcept;

    void print_ticks() const;                                           // stdout, nanoseconds
    void print_times(time_unit unit = time_unit::microsec) const;       // stdout
    void save_txt(std::string_view path, time_unit unit = time_unit::microsec) const;
    void save_csv(std::string_view path, time_unit unit = time_unit::microsec) const;
    void save_func_csv(std::string_view path) const;                    // nanoseconds

    void clear() noexcept;
    pid_t thread_id() const noexcept;        // kernel TID captured at construction
    std::size_t scope_count() const noexcept;
    const record_list* records_for(const char* scope_name) const noexcept;
};

class scope {                                // RAII; non-copyable, non-movable
public:
    explicit scope(const char* scope_name) noexcept;   // captures enter_ns
    ~scope() noexcept;                                  // calls stop()
    void stop() noexcept;                               // records once; later calls do nothing
};

}  // namespace profiler
```

## Invariants

- **One `manager` per thread** (`thread_local` in `instance()`). A
  worker's manager and the main thread's are different objects. There is
  no cross-thread merge; reports are per thread.
- Storage is `cstr_hash_map<record_list>` keyed by scope name, so the name
  is a **borrowed `const char*`** that must outlive the manager. Use string
  literals; see [`cstr_hash_map.md`](../sds/cstr_hash_map.md).
- A `scope` records exactly once: at `stop()`, or at destruction if
  `stop()` was not called. It records into the manager of the thread that
  calls `stop()`.
- Records accumulate without bound until `clear()`.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| `records_for` on an unseen name | Returns `nullptr` |
| `summarize` on an empty `record_list` | All four fields 0, including `min_ns` |
| A default-constructed `summary_data` | `min_ns == UINT64_MAX`; only `summarize` sets it to 0 |
| `print_*` / `save_*` | Skip names whose list is empty; order is hash-table order, unspecified |
| `save_*` cannot open the file | Returns silently; nothing reports the failure |
| `save_*` write fails mid-file | Not checked; the file may be truncated |
| `malloc` fails while a record is appended | The record is dropped silently (`malloc_vector::push_back`) |
| `new` fails on a first-seen name, or on a rehash | `std::terminate`: `add()` and the `manager` constructor are `noexcept` |
| `nullptr` scope name | `assert` aborts in a build without `NDEBUG`; undefined with `NDEBUG` |
| `clock_gettime` fails | `assert` aborts without `NDEBUG`; ignored with `NDEBUG` |
| `leave_ns < enter_ns` passed to `add` | Elapsed time wraps to a huge `uint64_t` in the summary |

## Known defects

- `profiler_scope.cpp` uses `<cassert>`, `std::ofstream` and `std::string`,
  all banned in `src/` by [`04-coding-style.md`](../04-coding-style.md)
  § "`std::` namespace policy". `assert` also means the null-name and clock
  checks vanish under `NDEBUG`, unlike `LNX_CHECK`.

## Notes

- The recording path is not free of `operator new`. `malloc_vector` grows
  with `malloc`, but `cstr_hash_map` allocates a node with `new` the first
  time a name is seen, and on every rehash. Do not record from code
  reachable from `operator new`.
- `records_for` returns a pointer to the map node's value. It stays valid
  across later `add()` calls, since nodes do not move on rehash, and is
  invalidated by `clear()`.
- `now_ns()` replaces `QueryPerformanceCounter` from the Windows original
  with `clock_gettime(CLOCK_MONOTONIC)`.

## Test plan

`tests/diagnostic/profiler_scope_test.cpp`:

- "profiler_scope: explicit add and summarize": `summarize` total, min,
  max, count on three hand-built records.
- "profiler_scope: empty summary is zeroed": asserts `min_ns == 0`.
- "profiler_scope: RAII scope records elapsed interval".
- "profiler_scope: stop is idempotent".
- "profiler_scope: nested scopes record independently".
- "profiler_scope: thread-local managers isolate records": distinct
  `thread_id()` and separate record lists on two threads.
- "profiler_scope: CSV reports include header and scope row": `save_csv`.
- "profiler_scope: raw function CSV reports nanosecond summary":
  `save_func_csv`.

Not tested: `save_txt`; `print_ticks`; `print_times`; `scope_count`;
units other than nanoseconds in output; the unopenable-file path.
