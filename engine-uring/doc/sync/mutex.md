# mutex — pthread-backed locks + RAII guards

> **Status:** landed
> **Source:** `src/sync/mutex.h`
> **Namespace:** `lnx`
> **Depends:** `check`

## Purpose

Thin `pthread`-backed mutual-exclusion primitives and their RAII guards, the
Linux counterpart to `std::mutex` / `std::shared_mutex` (banned by the no-STL
policy). Every `pthread_*` return code is checked with `LNX_CHECK`, so an
error the library reports traps at the call site. Misuse the library does not
report, such as relocking or unlocking from the wrong thread, is not caught;
see "Errors & edge cases".

## API

```cpp
namespace lnx {

class mutex {                          // pthread_mutex_t, default attributes; non-copyable, non-movable
public:
    mutex() noexcept;                  // LNX_CHECK(pthread_mutex_init(&_mtx, nullptr) == 0)
    ~mutex() noexcept;                 // LNX_CHECK(pthread_mutex_destroy(&_mtx) == 0)
    void lock() noexcept;
    bool try_lock() noexcept;          // true if acquired; EBUSY -> false; any other rc traps
    void unlock() noexcept;
};

class shared_mutex {                   // pthread_rwlock_t, default attributes; non-copyable, non-movable
public:
    shared_mutex() noexcept;           ~shared_mutex() noexcept;
    void lock_exclusive() noexcept;    bool try_lock_exclusive() noexcept;   void unlock_exclusive() noexcept;
    void lock_shared() noexcept;       bool try_lock_shared() noexcept;      void unlock_shared() noexcept;
};

class lock_guard {                     // locks in ctor, unlocks in dtor; non-copyable, non-movable
public:
    explicit lock_guard(mutex& m) noexcept;
    ~lock_guard();
};

class unique_lock {                    // movable, non-copyable
public:
    unique_lock() noexcept;                         // no mutex, owns nothing
    explicit unique_lock(mutex& m) noexcept;        // always locks; there is no defer-lock form
    ~unique_lock();                                 // unlocks only if it owns
    unique_lock(unique_lock&& other) noexcept;
    unique_lock& operator=(unique_lock&& other) noexcept;   // unlocks its own mutex first if it owns
    void lock();                                    // not noexcept
    void unlock() noexcept;
    bool try_lock() noexcept;
    mutex* release() noexcept;                      // drops the pointer WITHOUT unlocking
    bool owns_lock() const noexcept;
};

class shared_lock_guard    { public: explicit shared_lock_guard(shared_mutex& m) noexcept;    ~shared_lock_guard(); };
class exclusive_lock_guard { public: explicit exclusive_lock_guard(shared_mutex& m) noexcept; ~exclusive_lock_guard(); };

}  // namespace lnx
```

## Invariants

- `mutex` and `shared_mutex` are **non-copyable and non-movable**. They wrap
  an in-place `pthread_mutex_t` / `pthread_rwlock_t`.
- `lock_guard`, `shared_lock_guard` and `exclusive_lock_guard` are
  scope-bound and non-movable.
- `unique_lock` is movable. The moved-from lock holds no mutex and owns
  nothing. Its destructor unlocks only when it owns.
- Every lock and unlock path uses `LNX_CHECK`, which is always on. There is
  no `LNX_DCHECK` (see [`check.md`](../check.md)).
- Both locks are initialised with `nullptr` attributes. `mutex` is therefore
  `PTHREAD_MUTEX_DEFAULT`, which glibc implements as
  `PTHREAD_MUTEX_NORMAL`: no owner check, no deadlock detection.

## Errors & edge cases

| Condition | Behaviour |
|---|---|
| Any `pthread_*` call returns non-zero, other than `EBUSY` from a `try_*` | `LNX_CHECK` trap |
| `try_lock*` while contended | Returns `false`, no trap |
| `lock()` twice on one thread | Deadlocks. A normal mutex reports no error, so nothing traps. |
| `unlock()` from a thread that does not hold the lock, or when unlocked | Undefined (POSIX). A normal mutex does not report it, so nothing traps. |
| Destroying a locked `mutex` | Undefined (POSIX). Whether `pthread_mutex_destroy` returns an error, and so whether the destructor traps, is up to the library; not tested here. |
| `unique_lock` with no mutex (default or moved-from) | `lock()`, `unlock()` and `try_lock()` do nothing; `try_lock()` returns `false` |
| `unique_lock::release()` while owning | The mutex stays locked; the caller must unlock it |

## Notes

- `shared_mutex` is a `pthread_rwlock_t`: `lock_shared` takes the read lock,
  `lock_exclusive` the write lock. Default rwlock attributes on glibc prefer
  readers, so a steady stream of readers can starve a writer.
- `unique_lock::lock()` is the one non-`noexcept` member. It calls only
  `noexcept` functions, so nothing can actually propagate.

## Test plan

`tests/sync/mutex_test.cpp`:

- "mutex: lock and unlock acquire and release": `try_lock` from a second
  thread fails while a `lock_guard` holds the mutex, then succeeds.
- "mutex: multi-thread counter via lock_guard reaches expected total": four
  threads, 10 000 increments each.
- "unique_lock: default constructed is empty".
- "unique_lock: construction locks and destruction unlocks".
- "unique_lock: try_lock returns false when contended": the contended
  `try_lock` is on the `mutex`; the `unique_lock` part only re-acquires after
  `unlock()`.
- "unique_lock: move transfers ownership" (move construction only).
- "unique_lock: release relinquishes pointer without unlocking".
- "unique_lock: unlock then try_lock re-acquires".
- "shared_mutex: exclusive blocks shared via guard scopes".
- "shared_mutex: multiple shared holders coexist".
- "shared_mutex: read-heavy stress with single writer": one writer, four
  readers.

Not tested: move assignment of `unique_lock`; `unique_lock::lock()` after
`unlock()`; any trap path.
