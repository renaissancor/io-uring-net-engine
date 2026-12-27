# ring_buffer — bounded byte ring, two sync policies

> **Status:** landed
> **Source:** `src/sds/ring_buffer.h`
> **Namespace:** `sds`
> **Depends:** `sync/atomic`, `types`

## Purpose

One byte-oriented ring with two synchronization policies. A TCP recv/send
buffer and a cross-thread mesh edge are the **same structure**, differing
only in how the cursors are published. Every consumer therefore runs one
"byte ring, then parse length-prefixed frames" loop whether the bytes came
off a socket or off a peer thread.

Only the thread role is used today: `sds::pipe` edges in
`server-uring/src/mesh.h`. Nothing instantiates the `single` policy outside
the tests. The io_uring data path is planned (stage B, accepted
2026-09-03) and not started; the last code commit to server-uring/src is
07b3ebd (2026-09-01).

## API

```cpp
namespace sds {

// A policy owns the cursor pair and exposes it by role: p_* = producer side,
// c_* = consumer side; *_own reads the cursor this side writes, *_peer reads
// the other side's. All members are public.
struct ring_sync {
    struct single {                                   // one owning thread; plain cursors
        i64 enqueue_ = 0;
        i64 dequeue_ = 0;
        i64  p_own()  const noexcept;  i64 p_peer() const noexcept;  void p_publish(i64 v) noexcept;
        i64  c_own()  const noexcept;  i64 c_peer() const noexcept;  void c_publish(i64 v) noexcept;
    };
    struct spsc {                                     // one producer thread, one consumer thread
        lnx::cache_aligned<lnx::atomic64> enqueue_{0};   // producer-only writer
        lnx::cache_aligned<lnx::atomic64> dequeue_{0};   // consumer-only writer
        // *_own: load_relaxed; *_peer: load_acquire; *_publish: store_release
        i64  p_own()  const noexcept;  i64 p_peer() const noexcept;  void p_publish(i64 v) noexcept;
        i64  c_own()  const noexcept;  i64 c_peer() const noexcept;  void c_publish(i64 v) noexcept;
    };
};

template <usize N, typename Sync = ring_sync::spsc>
class ring_buffer {
    static_assert(N >= 2, "ring_buffer capacity must be >= 2");
    static_assert((N & (N - 1)) == 0, "ring_buffer capacity must be power of 2");
public:
    ring_buffer() noexcept = default;
    ~ring_buffer()         = default;
    // non-copyable, non-movable

    static constexpr usize capacity() noexcept;      // == N

    // ---- producer side ----
    usize free_size() const noexcept;
    bool  is_full()   const noexcept;
    usize enqueue(const byte* src, usize n) noexcept;                        // n or 0, all-or-nothing
    usize enqueue2(const byte* a, usize na, const byte* b, usize nb) noexcept; // na+nb or 0, one frame
    byte* direct_enqueue_ptr() noexcept;
    usize direct_enqueue_size() const noexcept;      // min(free, contiguous run to buffer end)
    void  commit_enqueue(usize k) noexcept;          // UNCHECKED, see Known defects

    // ---- consumer side ----
    usize used_size() const noexcept;
    bool  is_empty()  const noexcept;
    usize dequeue(byte* dst, usize n) noexcept;      // returns min(n, used_size())
    usize peek(byte* dst, usize n) const noexcept;   // same, without advancing
    const byte* direct_dequeue_ptr() const noexcept;
    usize direct_dequeue_size() const noexcept;      // min(used, contiguous run to buffer end)
    void  commit_dequeue(usize k) noexcept;          // UNCHECKED, see Known defects
};

}  // namespace sds
```

## Invariants

- **Bounded, never grows.** An enqueue that does not fit is refused
  (returns 0), never resized. Overflow is a backpressure signal
  (drop-and-close at the caller), not a grow trigger. Sizing the ring for the
  largest frame is the caller's job.
- **All N bytes usable.** Fullness is the counter delta
  (`used = enqueue_ - dequeue_`), so there is no wasted separator slot.
- **`single` policy:** one thread both produces and consumes. Plain `i64`
  cursors, no atomics.
- **`spsc` policy:** at most one thread enqueues and at most one dequeues.
  Each side loads its own cursor relaxed, the peer's cursor with acquire,
  and publishes with release. The two cursors sit on separate cache lines.
  Violating the one-producer, one-consumer contract is **undefined, with no
  runtime guard**; the policy name is the warning.
- `enqueue` and `enqueue2` advance the producer cursor once, after every
  region has landed, so a reader sees a whole frame or none of it.
- **Power-of-two N** (`static_assert`): the storage offset is
  `cursor & (N - 1)`.
- Non-copyable and non-movable. Callers keep it in pinned storage
  (`sds::static_vector`, fixed inline arrays), never a movable container.

## Errors & edge cases

| Case | Behaviour |
|---|---|
| `enqueue` with `n > free_size()` | Returns 0, writes nothing |
| `enqueue` with `n > N` | Always returns 0 |
| `enqueue2` with `na + nb > free_size()` | Returns 0, writes nothing; a header that fits alone does not land |
| `enqueue2` with `nb == 0` and `b == nullptr` | Legal; same as `enqueue(a, na)` |
| `dequeue` / `peek` with `n > used_size()` | Clamped to `used_size()` |
| Any copy with `n == 0`, possibly from `nullptr` | No `memcpy` call (UBSan-clean) |
| A frame straddling the wrap, read through `direct_dequeue_ptr` | Only the contiguous run is visible; read the frame with `dequeue()` or `peek()` instead |

## Known defects

- `commit_enqueue(k)` and `commit_dequeue(k)` do not check `k`. A `k` larger
  than `direct_enqueue_size()` publishes bytes that were never written and
  can push `used` past N, after which `free_size()` underflows to a huge
  value. A `k` larger than `used_size()` moves the consumer cursor past the
  producer and `used_size()` underflows the same way. Nothing traps. The
  caller must pass at most the size it was given.
- `enqueue2` adds `na + nb` without an overflow check. Sizes near
  `SIZE_MAX` wrap and pass the fit test. No caller passes such sizes today.

## Notes

- Storage is `alignas(lnx::CACHE_LINE_SIZE) byte buffer_[N]` after the policy
  object. The `spsc` policy is two cache lines, so the object is
  `128 + N` bytes; the `single` policy pads to one line.
- Cursors are monotonic `i64` counters; they do not wrap in practice.
- The byte API and the zero-copy hooks are identical across both policies.
  `sds::pipe<N>` is the alias for the `spsc` policy; see
  [`pipe.md`](pipe.md).
- This ring replaced a growable heap ring and a slot-typed
  `spsc_queue<T, N>`, both retired.
- Why the mesh between threads is a set of SPSC edges rather than MPSC
  inboxes:
  [`2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md`](../../../design-notes/2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md)
  § 5.2 (status: proposed). The drop-and-close backpressure rule comes from
  [`2026-05-19-chat-server-data-layout.md`](../../../design-notes/2026-05-19-chat-server-data-layout.md),
  one of the parts its front matter says still holds. Its single-`mmap`
  ring storage region was not built: this ring's storage is inline.

## Test plan

`tests/sds/ring_buffer_test.cpp`. All cases use the `single` policy unless
stated.

- "ring_buffer: starts empty".
- "ring_buffer: enqueue/dequeue round-trip".
- "ring_buffer: whole N usable, then all-or-nothing refusal (no resize)".
- "ring_buffer: a frame larger than N is refused whole".
- "ring_buffer: enqueue wraps around physical boundary".
- "ring_buffer: peek does not consume, reassembles across wrap".
- "ring_buffer: dequeue caps at used_size".
- "ring_buffer: zero-size operations are no-ops".
- "ring_buffer: enqueue2 joins two regions into one frame".
- "ring_buffer: enqueue2 is all-or-nothing on the PAIR".
- "ring_buffer: enqueue2 empty second region equals plain enqueue".
- "ring_buffer: enqueue2 splits correctly when the wrap falls inside the
  FIRST region".
- "ring_buffer: enqueue2 splits correctly when the wrap falls inside the
  SECOND region".
- "ring_buffer: enqueue2 matches a pre-assembled enqueue at every wrap
  offset".
- "ring_buffer: zero-copy enqueue hook (io_uring recv shape)".
- "ring_buffer: zero-copy dequeue hook (io_uring send shape)".
- "ring_buffer: spsc policy round-trips single-threaded too" (`spsc`).
- "ring_buffer: randomized single-owner ops match deque reference".
- "ring_buffer: 1M-frame SPSC stress preserves FIFO order" (`spsc`, two
  threads). The CI `concurrency-tsan` job runs the whole engine suite under
  `-fsanitize=thread`, this case included.

Not tested: `commit_*` with an oversized `k` (the known defects above).
