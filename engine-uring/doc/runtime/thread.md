# thread — pthread-backed thread wrapper

> **Status:** landed
> **Source:** `src/runtime/thread.h`
> **Namespace:** `lnx` (+ `lnx::this_thread`)
> **Depends:** `check`

## Purpose

A small RAII owner for a native pthread, plus current-thread helpers. The
Linux counterpart to `std::thread` / `std::jthread`, deliberately lower
level: it makes `pthread_create` / `join` / `detach` and `gettid()`
explicit. The entry point is C-style only (`void* (*)(void*)`), which is
what the server-uring role trampolines pass.

## API

```cpp
namespace lnx {

class thread {                                      // non-copyable; movable
public:
    thread() noexcept;                              // not joinable; native handle left uninitialised
    thread(void* (*fn)(void*), void* arg) noexcept; // pthread_create, default attributes; traps on failure
    ~thread() noexcept;                             // traps if still joinable
    thread(const thread&)            = delete;
    thread& operator=(const thread&) = delete;
    thread(thread&& other) noexcept;                // source becomes non-joinable
    thread& operator=(thread&& other) noexcept;     // traps if *this is joinable

    void      join()   noexcept;                    // traps if not joinable or on pthread error; fn's return value is discarded
    void      detach() noexcept;                    // traps if not joinable or on pthread error
    bool      joinable() const noexcept;
    pthread_t native_handle() const noexcept;
};

namespace this_thread {
    void      yield() noexcept;                     // sched_yield
    void      sleep_for_ns(int64_t ns) noexcept;    // clock_nanosleep(CLOCK_MONOTONIC); EINTR returns early
    pthread_t id() noexcept;                        // pthread_self
    int       kernel_tid() noexcept;                // syscall(SYS_gettid)
}

}  // namespace lnx
```

## Invariants

- **Non-copyable, movable.** A move transfers ownership; the moved-from
  `thread` is non-joinable. Move-assigning onto a joinable target traps.
- **Destroying a joinable thread traps** (`LNX_CHECK(!_joinable)`): call
  `join()` or `detach()` first. `std::thread` calls `std::terminate` here;
  the trap halts at the misuse site with the stack intact and keeps the
  primitive layer free of `std::terminate`.
- No name and no cached kernel TID. The current thread's TID comes from
  `this_thread::kernel_tid()`. Naming, if wanted, belongs to the caller.
- Every check is `LNX_CHECK`, always on. Thread operations are cold-path,
  so the branch costs nothing.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| `pthread_create` fails (out of memory, thread limit) | `LNX_CHECK` trap |
| `join` / `detach` on a non-joinable thread | `LNX_CHECK` trap |
| `join` from the thread itself (`EDEADLK`) or any other `pthread_*` error | `LNX_CHECK` trap |
| `native_handle()` on a default-constructed `thread` | Returns an uninitialised `pthread_t`; the value is meaningless |
| `native_handle()` on a moved-from `thread` | Returns the old handle; it no longer owns the thread |
| `sleep_for_ns` interrupted by a signal | `EINTR` accepted; returns early, not retried |
| `sleep_for_ns(0)` | Returns immediately |
| `sleep_for_ns` with a negative argument | The `timespec` is invalid, `clock_nanosleep` returns `EINVAL`, and `LNX_CHECK` traps |

## Notes

- POSIX cancellation is not used. Cooperative stop is a lifecycle flag in
  server-uring, documented in [`../../../server-uring/doc/thread_ctl.md`](../../../server-uring/doc/thread_ctl.md);
  the wake needed once a loop blocks in the kernel is server-uring/doc/10 § 9.
- Construction from a callable or lambda, `pthread_attr_t` (affinity, stack
  size, scheduling) and a cached TID are not built.

## Test plan

`tests/runtime/thread_test.cpp`:

- "thread: default constructed is not joinable".
- "thread: created thread runs the function and is joinable".
- "thread: detached thread runs and the wrapper is no longer joinable".
- "thread: move ctor transfers ownership".
- "thread: move assign transfers ownership".
- "thread: native_handle returns pthread_t": compared with `pthread_self()`
  inside the thread through `pthread_equal`.
- "this_thread::id and kernel_tid return current thread identities".
- "this_thread::yield is callable and returns".
- "this_thread::sleep_for_ns sleeps for approximately the requested
  duration": 10 ms requested, at least 8 ms observed.

Not tested: every trap path (destroying a joinable thread, double join,
move-assign onto a joinable target, negative sleep).
