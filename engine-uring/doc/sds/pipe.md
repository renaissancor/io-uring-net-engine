# pipe — bounded byte stream between two threads

> **Status:** landed
> **Source:** `src/sds/pipe.h`
> **Namespace:** `sds`
> **Depends:** `sds/ring_buffer`, `types`

## Purpose

A bounded byte stream between exactly two threads, one writer and one
reader. Semantically a `pipe(2)`: no message boundaries, no growth, and a
full pipe refuses the write rather than blocking or resizing.

It is the **same mechanism** as `sds::ring_buffer`, named for its other role:

| Type | Role | Sync | Used by |
|---|---|---|---|
| `sds::ring_buffer<N, ring_sync::single>` | socket I/O: io_uring fills the enqueue region, the owning worker parses the dequeue region | one thread, plain cursors | nothing yet; the io_uring data path is planned (stage B, accepted 2026-09-03) and not started |
| `sds::pipe<N>` | thread mesh: a peer writes frames in, the owner reads them out | two threads, `atomic64` acquire/release | `acceptor_to_worker_pipe` (64 KiB) and `worker_to_acceptor_pipe` (16 KiB) in `server-uring/src/mesh.h` |

## API

```cpp
namespace sds {

template <usize N>
using pipe = ring_buffer<N, ring_sync::spsc>;

}  // namespace sds
```

An alias, not a wrapper: no indirection, and the full `ring_buffer` byte API
is available unchanged.

## Invariants

- **SPSC contract:** at most one thread writes and at most one reads. No
  runtime guard.
- Every `ring_buffer` invariant applies: power-of-two `N`, all `N` bytes
  usable, all-or-nothing `enqueue` / `enqueue2`, never resizes.

## Errors & edge cases

Those of [`ring_buffer.md`](ring_buffer.md), including its known defects
(`commit_enqueue` / `commit_dequeue` do not check their argument).

## Notes

- **Why a separate name.** In a network engine, `ring_buffer` reads as "the
  socket recv/send buffer". Keeping `ring_buffer` for the io_uring side and
  `pipe` for the mesh side means a declaration never has to be read twice to
  learn which traffic it carries.
- **Framing is not this layer's job**, as it is not TCP's. A pipe moves
  bytes; `server-uring/src/mesh.h` puts `[header|body]` frames on top. Use
  `enqueue2()` to publish a header and body as one frame with no staging
  buffer.
- Because the byte API is identical across both roles, a frame-parse loop
  written as a template over the byte API serves socket bytes and
  peer-thread bytes alike.
- The framing layer is documented in
  [`../../../server-uring/doc/mesh.md`](../../../server-uring/doc/mesh.md).

## Test plan

No dedicated test file; `pipe` is an alias.

- `tests/sds/ring_buffer_test.cpp` "ring_buffer: spsc policy round-trips
  single-threaded too" and "ring_buffer: 1M-frame SPSC stress preserves FIFO
  order" exercise `ring_buffer<N, ring_sync::spsc>`, the type `pipe` names.
- `server-uring/tests/mesh_test.cpp` frames messages over `sds::pipe`,
  including "mesh: frames straddling the pipe wrap round-trip intact" and
  "mesh: enqueue2 frames survive a real producer thread intact".
