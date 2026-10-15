# atomic — scalar atomics + cache-line alignment

> **Status:** landed
> **Source:** `src/sync/atomic.h`
> **Namespace:** `lnx`
> **Depends:** none (`<cstddef>`, `<cstdint>`, GCC/Clang `__atomic_*` builtins)

## Purpose

Project-owned atomic scalar types, the no-STL substitute for `std::atomic`,
plus a cache-line alignment wrapper. Built on the compiler `__atomic_*`
builtins so the memory ordering is explicit at every call site. In the
engine, [`ring_buffer`](../sds/ring_buffer.md) uses it for its two cursors.
Outside the engine, `server-uring/src/thread_ctl.h` uses it for lifecycle
state, kernel TID and heartbeat. [`runtime/thread`](../runtime/thread.md)
does not include it.

## API

```cpp
namespace lnx {

inline constexpr std::size_t CACHE_LINE_SIZE = 64;

template <typename T>
struct cache_aligned {
    alignas(CACHE_LINE_SIZE) T value;
    template <typename... Args> explicit cache_aligned(Args&&... args) noexcept;
    T* operator->() noexcept;              const T* operator->() const noexcept;
    T& get() noexcept;                     const T& get() const noexcept;
};

class atomic32 {                           // wraps int32_t; non-copyable, non-movable
public:
    explicit atomic32(int32_t val = 0) noexcept;
    int32_t load() const noexcept;                 void store(int32_t) noexcept;          // seq_cst
    int32_t load_relaxed() const noexcept;         int32_t load_acquire() const noexcept;
    void    store_relaxed(int32_t) noexcept;       void    store_release(int32_t) noexcept;
    int32_t fetch_add(int32_t) noexcept;           int32_t fetch_sub(int32_t) noexcept;   // return OLD value
    int32_t fetch_and(int32_t) noexcept;           int32_t fetch_or(int32_t) noexcept;
    int32_t fetch_xor(int32_t) noexcept;
    int32_t increment() noexcept;                  int32_t decrement() noexcept;          // return NEW value
    int32_t exchange(int32_t) noexcept;                                                   // returns OLD value
    int32_t compare_exchange(int32_t desired, int32_t expected) noexcept;                 // returns OBSERVED value
    atomic32& operator=(int32_t) noexcept;
    int32_t operator++() noexcept;   int32_t operator--() noexcept;                       // NEW value
    int32_t operator++(int) noexcept; int32_t operator--(int) noexcept;                   // OLD value
    int32_t operator+=(int32_t) noexcept;  int32_t operator-=(int32_t) noexcept;          // NEW value, not a reference
    int32_t operator&=(int32_t) noexcept;  int32_t operator|=(int32_t) noexcept;
    int32_t operator^=(int32_t) noexcept;
};

class atomic64 { /* the same surface over int64_t */ };

class atomic_ptr {                         // wraps void*; non-copyable, non-movable
public:
    explicit atomic_ptr(void* val = nullptr) noexcept;
    void* load() const noexcept;                   void store(void*) noexcept;            // seq_cst
    void* load_relaxed() const noexcept;           void* load_acquire() const noexcept;
    void  store_relaxed(void*) noexcept;           void  store_release(void*) noexcept;
    void* exchange(void*) noexcept;
    void* compare_exchange(void* desired, void* expected) noexcept;
    atomic_ptr& operator=(void*) noexcept;
};

inline void memory_barrier() noexcept;     // __atomic_thread_fence(__ATOMIC_SEQ_CST)

static_assert(sizeof(atomic32) == sizeof(int32_t));
static_assert(sizeof(atomic64) == sizeof(int64_t));
static_assert(sizeof(atomic_ptr) == sizeof(void*));
static_assert(alignof(cache_aligned<atomic32>) == CACHE_LINE_SIZE);

}  // namespace lnx
```

## Invariants

- All three atomic classes are **non-copyable and non-movable**. An atomic
  has identity; copying one is meaningless.
- Every operation without a suffix is **seq_cst**, including the operators.
  Only `*_relaxed`, `load_acquire` and `store_release` use weaker orderings.
- `compare_exchange(desired, expected)` takes **desired first**, uses a
  strong CAS with seq_cst on both success and failure, and **returns the
  observed value**. The caller learns success by comparing it to `expected`.
- The compound operators return the new value by value, not `*this`.
  `a += 1 += 1` does not compile.
- The four `static_assert`s at the end of the header hold on every build.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| Any operation | Total. No error path, no trap. |
| Mixed atomic and plain access to the same object | Data race in the caller. Not detected here; TSan finds it. |
| `compare_exchange` read as a `bool` | Compiles, and is wrong: a non-zero observed value converts to `true` whether or not the swap happened. |
| `int32_t` overflow on `fetch_add` / `increment` | Wraps (the builtins are defined on two's complement). |

## Notes

- `cache_aligned<T>` forwards its constructor arguments to `T` and proxies
  `->`. It places each wrapped value on its own 64-byte line.
- A plain `atomicNN` is exactly its scalar size, so it packs into structs
  without padding.
- The header uses unqualified `int32_t` / `int64_t`. They resolve through
  `<cstdint>` putting the names in the global namespace, which glibc does.

## Test plan

`tests/sync/atomic_test.cpp`:

- "atomic32: load store and arithmetic mirror WinAtomic shape" covers
  `load`, `store`, `load_acquire`, `increment`, `decrement`, prefix and
  postfix `++` / `--`, `+=`, `-=`, `exchange`.
- "atomic32: fetch and bitwise operations return expected values" covers
  every `fetch_*` and `|=`, `&=`, `^=`.
- "atomic32: compare_exchange returns observed old value" covers success
  and failure of the CAS.
- "atomic64: arithmetic works across threads" runs four threads of 10 000
  `increment()` each and checks the total.
- "atomic_ptr: exchange and compare_exchange use pointer values" covers
  `load`, `exchange`, `load_acquire`, and CAS success and failure.
- "atomic wrappers are naturally sized unless explicitly aligned" repeats
  the `static_assert`s at run time.

Not tested: `load_relaxed`, `store_relaxed`, `store_release`, `operator=`
on all three classes; every `atomic64` operation except `increment` and
`load`; `atomic_ptr::store`; `cache_aligned`'s constructor forwarding,
`->` and `get()`; `memory_barrier()`.
