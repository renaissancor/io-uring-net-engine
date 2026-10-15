# packet_pool — per-thread three-bucket byte pool over one `mmap` region

> **Status:** landed
> **Source:** `src/memory/packet_pool.h` + `src/memory/packet_pool.cpp`
> **Namespace:** `mem`
> **Depends:** `types`, `check`; `{fmt}` for the fatal diagnostics

## Purpose

Fixed-latency allocation for packet-sized objects on the thread that owns
them. Each thread has its own pool: one anonymous `mmap` region carved into
three buckets (64, 256, 1024 B) with intrusive free lists, no atomics, and
no allocation on the hot path once pre-warmed.

## API

```cpp
namespace mem {

class packet_pool {
public:
    static constexpr usize k_bucket_size_64   = 64;
    static constexpr usize k_bucket_size_256  = 256;
    static constexpr usize k_bucket_size_1024 = 1024;

    static constexpr usize k_prewarm_64   = 256;   // blocks per bucket
    static constexpr usize k_prewarm_256  = 256;
    static constexpr usize k_prewarm_1024 = 512;

    static constexpr usize k_bucket_count = 3;

    // Meyers thread_local singleton. First call on a thread mmaps the
    // region; thread exit munmaps it via the dtor.
    static packet_pool& instance() noexcept;

    // Populate intrusive free lists for all three buckets from the
    // arena. Idempotent — safe to call once per worker thread startup.
    void prewarm() noexcept;

    // Hot-path acquire. `size` selects the smallest bucket that fits
    // (<=64 → 64, <=256 → 256, <=1024 → 1024). > 1024 is fatal.
    // Empty free list is fatal.
    void* acquire(usize size) noexcept;

    // Hot-path release. Must be called on the acquiring thread, with
    // the same `size` class that was acquired.
    void release(void* p, usize size) noexcept;

    // Diagnostic accessor: blocks currently outstanding in the bucket
    // that holds `bucket_size`-byte allocations.
    usize in_use(usize bucket_size) const noexcept;

    packet_pool(const packet_pool&)            = delete;
    packet_pool& operator=(const packet_pool&) = delete;
    packet_pool(packet_pool&&)                 = delete;
    packet_pool& operator=(packet_pool&&)      = delete;
};

}  // namespace mem
```

The constructor and destructor are private; `instance()` is the only way to
reach a pool.

Region size is `Σ align_up(bucket_size × prewarm, 16) + 4096` slack:
16 KiB + 64 KiB + 512 KiB + 4 KiB = 610 304 B (596 KiB) per thread. The
slack sits after the 1024 B bucket and belongs to no bucket.

## Invariants

- **Alloc-thread == free-thread.** A block acquired on thread A must be
  released on thread A. This is what makes the pool atomic-free. A
  cross-thread release traps (see below), because the releasing thread's
  pool range-checks the pointer against its own region.
- **Pre-warm before first acquire.** `prewarm()` must run on each thread
  before that thread's first `acquire()`. There is no lazy fill.
- **Exhaustion is fatal.** An empty bucket means the pre-warm constant is
  wrong for the workload. The pool does not grow, spill to `malloc`, or
  return `nullptr`.
- After a fresh `prewarm()`, blocks come out lowest address first: the free
  list is built in reverse.
- One region per thread, mapped in the constructor, unmapped in the
  destructor at thread exit. Blocks still held at thread exit become
  dangling.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| `acquire(size)` with `size > 1024` | `LNX_CHECK` trap in bucket selection |
| `acquire()` before `prewarm()` | Prints `thread_id` and `requested_size` to stderr, flushes, then `LNX_CHECK` trap |
| `acquire()` on an exhausted bucket | Prints `thread_id`, `bucket_size`, `prewarm_count`, `current_in_use` to stderr, flushes, then `LNX_CHECK` trap |
| `release(nullptr, size)` | `LNX_CHECK` trap |
| `release(p, size)` with `size > 1024` | `LNX_CHECK` trap in bucket selection |
| `release(p, size)` with a different size class than acquired | `LNX_CHECK` trap: `p` lies outside the chosen bucket's range |
| `release()` on a different thread than `acquire()` | `LNX_CHECK` trap: `p` lies outside this thread's region |
| `release()` when that bucket's `in_use` is 0 | `LNX_CHECK` trap |
| `release()` of a block already released, while `in_use > 0` | **Not detected.** The block goes on the free list twice and two later `acquire()` calls return it. |
| `release()` of a pointer inside the bucket's range but not on a block boundary | **Not detected.** The free list is corrupted. |
| `mmap` or `munmap` failure | `LNX_CHECK` trap |
| `prewarm()` called twice | Second call is a no-op |

## Notes

- `instance()` is a function-local `thread_local`, so each thread maps its
  region on first touch, not at process start.
- Bucket sizes and pre-warm counts are compile-time constants. Retuning is a
  rebuild; the exhaustion diagnostic prints the numbers needed to choose new
  values.
- `packet_pool.h` is in the public `FILE_SET` in `engine-uring/CMakeLists.txt`
  and is installed. The 2026-05-21 review's statement that it is not in the
  FILE_SET no longer holds.
- Status of the review items in
  [`2026-05-21-packet-pool-review.md`](../../../design-notes/2026-05-21-packet-pool-review.md):
  items 1 and 7 were resolved by deleting the worker trampoline. Items 2, 3
  and 4 landed: the flush before the trap, the distinct before-prewarm
  diagnostic, and `thread_id` in both diagnostics
  (`src/memory/packet_pool.cpp:111-131`). Items 5, 6 and 8 are open: the
  `/proc/self/maps` munmap check, double-release detection, and the
  alignment check on release. The two undetected cases in the table above
  are items 6 and 8.
- No general-purpose or size-class allocator exists here. Earlier designs
  for a 48-class TLS allocator and a typed cs/sc packet pool were never
  built; they are dated deliberation under
  [`../../../design-notes/unbuilt-specs-2026-05/`](../../../design-notes/unbuilt-specs-2026-05/).

## Test plan

`tests/memory/packet_pool_test.cpp`. Each case runs on its own
`lnx::thread`, or in a forked child for the traps, because pool state is
per thread.

- "packet_pool: prewarm fills the free list to capacity": acquires all 256
  blocks of the 64 B bucket. The thread function returns a failure
  sentinel, but the test does not read it; it passes if the thread does not
  trap.
- "packet_pool: acquire/release round-trip returns the same block".
- "packet_pool: each size routes to a distinct bucket region".
- "packet_pool: exhausting a bucket fires LNX_CHECK (fatal trap)": forked
  child; accepts SIGTRAP, SIGILL or SIGABRT.
- "packet_pool: acquire before prewarm fires LNX_CHECK (fatal trap)": forked
  child.
- "packet_pool: thread exit munmaps the region cleanly": counts
  `/proc/self/maps` entries of the region's size before and after (review
  item 5 calls this fragile).
- "packet_pool: prewarm + acquire works on a freshly spawned thread".

Not tested: every `release()` trap (null, wrong size class, wrong thread,
`in_use == 0`); the 256 B and 1024 B buckets at exhaustion; the two
undetected cases.
