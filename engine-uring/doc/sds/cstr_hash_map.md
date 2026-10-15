# cstr_hash_map — chained hash map keyed by C-string pointers

> **Status:** landed
> **Source:** `src/sds/cstr_hash_map.h`
> **Namespace:** `sds`
> **Depends:** none (`<cstddef>`, `<iterator>`, `<utility>` for `std::move` / `std::pair`)

## Purpose

A separate-chaining hash map with `const char*` keys, the no-STL substitute
for `std::unordered_map<const char*, V>` where keys are stable strings such
as literals in `.rodata`. djb2 hash, power-of-two bucket count, 0.75 load
factor. Its one consumer in the engine is
[`diagnostic/profiler_scope`](../diagnostic/profiler_scope.md)
(`stat_table`).

## API

```cpp
namespace sds {

template <typename V>
class cstr_hash_map {
public:
    class iterator;          // forward; see Notes for reference / pointer
    class const_iterator;

    explicit cstr_hash_map(std::size_t capacity = 64);   // NOT noexcept; rounded up to a power of 2
    ~cstr_hash_map() noexcept;
    cstr_hash_map(const cstr_hash_map&)            = delete;
    cstr_hash_map& operator=(const cstr_hash_map&) = delete;
    cstr_hash_map(cstr_hash_map&& other) noexcept;              // steals buckets; source: no buckets, capacity 0
    cstr_hash_map& operator=(cstr_hash_map&& other) noexcept;   // clears and frees own buckets, then steals

    std::size_t size() const noexcept;
    bool        empty() const noexcept;
    float       load_factor() const noexcept;     // 0.0 when capacity is 0
    std::size_t capacity() const noexcept;        // bucket count
    void        reserve(std::size_t new_capacity) noexcept;   // grow only; rehashes

    iterator       begin() noexcept;          iterator       end() noexcept;
    const_iterator begin() const noexcept;    const_iterator end() const noexcept;

    iterator       find(const char* key) noexcept;            // end() if absent
    const_iterator find(const char* key) const noexcept;
    bool contains(const char* key) const noexcept;
    void insert(const char* key, V value) noexcept;           // upsert: existing value is move-assigned
    V&   operator[](const char* key) noexcept;                // inserts V{} if absent
    void erase(const char* key) noexcept;                     // no-op if absent
    void clear() noexcept;                                    // deletes every node; keeps bucket array
};

}  // namespace sds
```

## Invariants

- **Keys are borrowed, not owned.** The map stores the `const char*`
  verbatim, with no copy. Every inserted key **must outlive its entry**.
  Equality is by string content (`cstr_cmp`); lookup is djb2 hash, then
  content compare along the chain.
- Bucket count is always a power of two; `bucket = hash & (capacity - 1)`.
- Before adding a **new** key, the table doubles when
  `size + 1 > (size_t)(capacity * 0.75)`. Updating an existing key never
  rehashes.
- **Non-copyable, movable.** A moved-from map has no bucket array and
  capacity 0; the next `insert` or `operator[]` allocates 64 buckets, so it
  is reusable.
- Not thread-safe.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| `find` / `contains` on an absent key | `end()` / `false` |
| `operator[]` on an absent key | Inserts `V{}` and returns a reference to it |
| `insert` on an existing key | Value move-assigned; size unchanged |
| `erase` on an absent key | No-op |
| `nullptr` key | Undefined: the hash dereferences it |
| Key storage freed while the entry is live | Undefined |
| `new` fails in the constructor | Throws `std::bad_alloc` to the caller (the constructor is not `noexcept`) |
| `new` fails in `insert`, `operator[]`, `reserve` or a rehash | `std::terminate`: these are `noexcept`, so `bad_alloc` cannot leave them |
| Any rehash (`reserve`, or growth in `insert` / `operator[]`) | Every iterator is invalidated; references to values stay valid (nodes are not moved) |
| `erase` | Invalidates iterators to the erased entry only |

## Notes

- Nodes and the bucket array come from `new` / `delete`, unlike
  [`malloc_vector`](malloc_vector.md). Code reachable from `operator new`
  must not use this map.
- Iteration order is bucket order, then chain order; it is unspecified to
  callers and changes on rehash.
- `iterator::reference` is a proxy `{const char* first; V& second;}` with
  `key()` / `value()` accessors, and `iterator::pointer` wraps one so that
  `it->first`, `it->second` and `it->value()` all work. `iterator` also has
  `key()` and `value()` directly. `value_type` is
  `std::pair<const char*, V>`, but `*it` is the proxy, not a pair.
- `cstr_hash_map(0)` and `cstr_hash_map(1)` both give one bucket.

## Test plan

`tests/sds/cstr_hash_map_test.cpp`:

- "cstr_hash_map: construct empty".
- "cstr_hash_map: insert and find literal keys".
- "cstr_hash_map: insert updates existing key".
- "cstr_hash_map: operator[] inserts default value and returns reference".
- "cstr_hash_map: erase removes only the selected key".
- "cstr_hash_map: clear removes all elements and keeps table reusable".
- "cstr_hash_map: rehash preserves existing values": eight keys into two
  buckets; checks `capacity() > 2`, not the exact threshold.
- "cstr_hash_map: collision chain stores both values".
- "cstr_hash_map: content comparison finds equivalent nonliteral key".
- "cstr_hash_map: const lookup and iteration".
- "cstr_hash_map: iterators expose entry-like access".
- "cstr_hash_map: move transfers ownership": move construction, reuse of
  the moved-from map, move assignment.
- "cstr_hash_map: randomized operations match unordered_map oracle": 5 000
  random `insert` / `operator[]` / `erase` / `find` steps over 128 keys,
  then a full iteration against the oracle.

Not tested: `reserve`; `load_factor`; the exact rehash threshold; any
allocation failure.
