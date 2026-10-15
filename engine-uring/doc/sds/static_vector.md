# static_vector — inline fixed-capacity vector for pinned objects

> **Status:** landed
> **Source:** `src/sds/static_vector.h`
> **Namespace:** `sds`
> **Depends:** `check`, `types`

## Purpose

Inline fixed-**capacity**, variable-**size** vector: `N` slots live inside the
object (no heap), and `size()` grows `0..N` as `emplace_back` placement-news a
`T` into the next free slot. It exists to hold **non-default-constructible AND
non-movable, address-pinned** types, which `std::array`, `std::vector` and
`sds::malloc_vector` cannot. Its one consumer outside tests is the
supervisor's worker table, `sds::static_vector<worker_ctl, roster::k_worker_count>`
in `server-uring/src/main.cpp`.

## API

```cpp
namespace sds {

template <typename T, usize N>   // N >= 1 (static_assert)
class static_vector {
public:
    static_vector() noexcept;    // leaves slots uninitialized
    ~static_vector() noexcept;   // destroys live elements
    // non-copyable, non-movable

    static constexpr usize capacity() noexcept;   // == N
    usize size()  const noexcept;
    bool  empty() const noexcept;
    bool  full()  const noexcept;

    template <typename... Args>
    T& emplace_back(Args&&... args) noexcept;   // constructs in place; traps on overflow
    void pop_back() noexcept;                    // destroys last; traps on empty
    void clear()    noexcept;                    // destroys all in reverse order

    T&       operator[](usize i) noexcept;       // traps on i >= size()
    const T& operator[](usize i) const noexcept;
    T&       front() noexcept;  const T& front() const noexcept;   // trap on empty
    T&       back()  noexcept;  const T& back()  const noexcept;   // trap on empty
    T*       data()  noexcept;  const T* data()  const noexcept;
    T*       begin() noexcept;  const T* begin() const noexcept;   // live prefix [0, size())
    T*       end()   noexcept;  const T* end()   const noexcept;
};

}  // namespace sds
```

## Invariants

- Storage is `N` inline slots (a `union { T _slot[N]; }`), **no heap**.
- **Non-copyable and non-movable**: elements may be address-pinned, so the
  container cannot relocate them.
- Element lifetimes are managed by hand: `emplace_back` constructs; `pop_back` /
  `clear` / the destructor destroy, in reverse construction order.
- **Not thread-safe.** Single-owner by contract.
- Capacity is a hard contract, not a negotiation; see the table below.

## Errors & edge cases

| Condition | Behavior |
|---|---|
| `emplace_back` when `size() == N` | `LNX_CHECK` trap |
| `pop_back` / `front` / `back` when empty | `LNX_CHECK` trap |
| `operator[]` with `i >= size()` | `LNX_CHECK` trap |
| `T`'s constructor throws inside `emplace_back` | `std::terminate`, since `emplace_back` is `noexcept`; `size()` is not incremented |

The traps are always on, in debug and release: overflow and out-of-range
access are bugs, not recoverable conditions.

## Notes

- The `union` wrapper gives `T`'s alignment for free and leaves slots
  uninitialized without `std::launder` or manual `alignas`.
- `data()`/`begin()` return `_slot`; iteration covers only the live prefix
  `[0, size())`, not the full `N` capacity.

## Test plan

`tests/sds/static_vector_test.cpp` uses a non-default-constructible,
non-movable `tracked` element that counts live instances:

- "static_vector: starts empty": `empty`, `full`, `size`, `capacity`.
- "static_vector: emplace_back grows size and returns the element": also
  `operator[]`, `front`, `back`.
- "static_vector: fills to capacity then reports full".
- "static_vector: pop_back destroys only the last element".
- "static_vector: clear destroys every live element".
- "static_vector: destructor destroys the live prefix exactly once".
- "static_vector: carries non-movable elements without relocating them":
  address of element 0 is unchanged after further emplaces.
- "static_vector: iterates the live prefix in insertion order".

Not tested: every trap (overflow, `pop_back` / `front` / `back` on empty,
`operator[]` out of range), since the suite has no death-test harness; the
reverse order of destruction (the tests count destructions, they do not
order them); the `const` overloads.

Design context: the supervisor storage decision that introduced this unit
is [`2026-06-06-supervisor-init-and-acceptor-lobby.md`](../../../design-notes/2026-06-06-supervisor-init-and-acceptor-lobby.md).
