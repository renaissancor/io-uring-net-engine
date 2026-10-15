# malloc_vector — malloc-backed vector for trivially-copyable values

> **Status:** landed
> **Source:** `src/sds/malloc_vector.h`
> **Namespace:** `sds`
> **Depends:** none (`<cstdlib>` malloc/free, `<cstring>` memcpy, `<iterator>`, `<type_traits>`)

## Purpose

A `std::vector`-shaped dynamic array backed by `malloc` / `free` instead of
`new` / `delete`. It exists for code that must not re-enter the global
`operator new`, such as an allocation tracker. Elements are restricted to
trivially-copyable types so growth is a flat `memcpy`. Its one consumer in
the engine is [`diagnostic/profiler_scope`](../diagnostic/profiler_scope.md)
(`record_list`).

## API

```cpp
namespace sds {

template <typename T>   // static_assert(std::is_trivially_copyable_v<T>)
class malloc_vector {
public:
    class iterator;         // see Notes: tagged random-access, but bidirectional only
    class const_iterator;

    explicit malloc_vector(std::size_t capacity = 4) noexcept;
    ~malloc_vector() noexcept;                          // free()s storage
    malloc_vector(const malloc_vector&)            = delete;
    malloc_vector& operator=(const malloc_vector&) = delete;
    malloc_vector(malloc_vector&& other) noexcept;      // steals buffer; source becomes size 0, capacity 0
    malloc_vector& operator=(malloc_vector&& other) noexcept;   // frees own buffer, then steals

    iterator begin() noexcept;              iterator end() noexcept;
    const_iterator begin() const noexcept;  const_iterator end() const noexcept;

    bool        empty() const noexcept;
    std::size_t size() const noexcept;
    std::size_t capacity() const noexcept;

    void reserve(std::size_t capacity) noexcept;        // grow only; memcpy old -> new
    void resize(std::size_t size) noexcept;             // moves size only; no value-initialisation
    void push_back(const T& value) noexcept;            // doubles capacity when full (4 if capacity is 0)
    void pop_back() noexcept;                           // no-op when empty
    void clear() noexcept;                              // size -> 0, capacity kept

    iterator find(const T& value) noexcept;             // linear scan with ==; end() if absent
    iterator erase(iterator pos) noexcept;              // shift down; end() if pos is not a live element
    iterator insert(iterator pos, const T& value) noexcept;    // shift up; end() if pos > end() or growth fails

    T& at(std::size_t index) noexcept;                  // NOT bounds-checked
    T& operator[](std::size_t index) noexcept;
    T& front() noexcept;    T& back() noexcept;
    T* data() noexcept;
    // + const overloads of at, operator[], front, back, data
};

}  // namespace sds
```

## Invariants

- The element type is **trivially copyable** (`static_assert`). Growth
  relocates with `memcpy`, and no element constructor or destructor is ever
  called.
- **Non-copyable, movable.** A move steals the buffer and leaves the source
  with no buffer, size 0 and capacity 0. This is the opposite of
  [`static_vector`](static_vector.md), which is pinned.
- Storage comes from `malloc` / `free` only, never `new` / `delete`.
- `push_back` and `insert` double the capacity when full, or take 4 when the
  capacity is 0.
- Not thread-safe.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| `at`, `operator[]`, `front`, `back` out of range or on empty | Undefined. No bounds check and no `LNX_CHECK`; `at` is the same as `operator[]`. |
| `malloc` fails in the constructor | `capacity()` is 0; no trap |
| `malloc` fails in `reserve` | Silent no-op; old buffer kept |
| `malloc` fails while `push_back` grows | Silent no-op; the value is not appended. Check `size()` if data must not be lost. |
| `malloc` fails while `insert` grows | Returns `end()`; nothing inserted |
| `resize(n)` with `n > capacity()` and growth fails | Size unchanged, silently |
| `resize(n)` growing | New slots hold whatever `malloc` left; not zeroed |
| `erase(end())` or a position at or past `size()` | Returns `end()`; no change |
| `insert` at a position past `end()` | Returns `end()`; no change |
| An iterator from another vector passed to `erase` / `insert` | Undefined (pointer subtraction across objects) |
| `pop_back` on empty | No-op |

## Notes

- `iterator` and `const_iterator` declare `std::random_access_iterator_tag`
  but provide only `*`, `->`, prefix and postfix `++` / `--`, `==` and `!=`.
  There is no `+`, `-`, `[]` or `<`. Range-for works; an algorithm that
  relies on the tag to do iterator arithmetic will not compile.
- `find` uses `T::operator==`; `T` must be equality-comparable to call it.
- `insert` captures the index before growing, so a reallocation does not
  invalidate the insertion point.
- `end()` on a vector with no buffer returns an iterator over `nullptr`,
  equal to `begin()`.

## Test plan

`tests/sds/malloc_vector_test.cpp`:

- "malloc_vector: construct empty with initial capacity".
- "malloc_vector: push_back grows and preserves values": checks
  `capacity() >= 3` after growing from 2, not the doubling itself.
- "malloc_vector: reserve and resize adjust storage".
- "malloc_vector: insert and erase at iterator positions": also `find`.
- "malloc_vector: find returns end for missing values".
- "malloc_vector: pop_back and clear only adjust size".
- "malloc_vector: const iteration reads values".
- "malloc_vector: move transfers malloc storage": move construction and
  move assignment.
- "malloc_vector: stores trivial aggregate records".

Not tested: the exact doubling rule; growth from capacity 0; any `malloc`
failure path; `erase` / `insert` at invalid positions; `pop_back` on empty.
