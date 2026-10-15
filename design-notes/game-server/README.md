# Game server — imported design body

> **Provenance.** These 20 documents came from `iouring-net-server`, a separate
> repository created by the two-repo split that
> [`../2026-05-14-project-split.md`](../2026-05-14-project-split.md) argued for
> and that was later rejected. The repository is gone; its history is grafted
> into this one and its design survives here unedited.
>
> **The "Status" section and the build commands below describe that
> repository as of 2026-07-04.** They are kept as provenance; the commands do
> not run here and nothing under "Status" is current. Its scope decision is
> recorded as [`../2026-05-21-chat-only-scope-reconstructed.md`](../2026-05-21-chat-only-scope-reconstructed.md).
>
> **Names in the text below are the names of the time.** `iouring-net-lib` is
> today's [`../../engine-uring/`](../../engine-uring/). `iouring-net-server` is
> the product this set describes, which was never built. Today's
> [`../../server-uring/`](../../server-uring/) is a chat server written against
> the current engine, not this design. Link *targets* were repointed at the
> monorepo on import and link *text* was left alone, but not every target
> resolves: three links in `docs/04-protocol.md` point into the
> `SelectServer` reference repository, which is not in this tree. Two targets
> never had an equivalent here (`wiki/network/packet_framing.md` and
> `packet_handler.md`, library pages that never landed). On 2026-10-15 their
> links were moved off the deleted `engine-uring/doc/network/` onto the nearest
> unbuilt spec: framing to
> [`../unbuilt-specs-2026-05/network-packet_header.md`](../unbuilt-specs-2026-05/network-packet_header.md),
> handler to
> [`../unbuilt-specs-2026-05/network-cs_packet.md`](../unbuilt-specs-2026-05/network-cs_packet.md).
> Neither spec was built either.
>
> **The v0 scaffold is not here.** `server/`, `tests/`, and the CMake presets
> were dropped on import: their claim — that a product builds against the
> installed library through `find_package` — is proven in this repo by the
> `engine-uring` hello example and the install-prefix boundary gate in CI.

## Status of each file (2026-10-15)

The pivot of 2026-05-17 and the chat-only scope of 2026-05-21 left this set
describing a product nobody is building. Most of it is history. Four parts
are still cited from live docs and are worth keeping:

- `docs/04-protocol.md` § "Parity with the Windows reference": preconditions
  P1–P6 and consequences (A)–(D). Cited by
  [`../../engine-uring/doc/00-overview.md`](../../engine-uring/doc/00-overview.md)
  and [`../../engine-uring/doc/08-test-strategy.md`](../../engine-uring/doc/08-test-strategy.md).
- `docs/05-codegen.md:171-384`: the wire-offset rule. Fields are read at
  offsets computed from the schema, never from the C++ struct layout.
- `docs/07-ci.md:156-429`: the boundary checks. Cited by
  `engine-uring/CMakeLists.txt:82`.
- `docs/06-test-strategy.md:122-228`: who owns cross-platform replay and the
  deframer fuzz harness.

| file | describes | status | unique content worth keeping |
|---|---|---|---|
| `README.md` | provenance, and the source repository's front page | provenance; "Status" and the build commands describe 2026-07-04 | this table |
| `docs/README.md` | index of `docs/` | abandoned product; its claim at `:5` that the numbering parallels the library's `docs/` holds only for 00, 02 and 07 against [`engine-uring/doc/`](../../engine-uring/doc/) | none |
| `docs/00-overview.md` | goal, component inventory, tenets, non-goals | abandoned product; banner of 2026-07-04 | none |
| `docs/01-architecture.md` | coroutine runtime, module and target graph, dispatcher | contradicts [`server-uring/doc/10`](../../server-uring/doc/10-realtime-server-architecture.md): no coroutines, no `service` / `session` API | one dispatcher per worker, restated in `docs/08` |
| `docs/02-build-and-toolchain.md` | product additions to the toolchain | duplicated by [`engine-uring/doc/02`](../../engine-uring/doc/02-build-and-toolchain.md); the additions are for codegen, which does not exist | none |
| `docs/03-cmake.md` | `find_package` consumption, codegen step, presets | the `find_package` seam is still true, duplicated by [`engine-uring/doc/05-cmake.md`](../../engine-uring/doc/05-cmake.md); its preset list has `floor`, which that doc lacks | the codegen CMake step, if codegen returns |
| `docs/04-protocol.md` | 4-byte `[u16 size][u16 id]` frame, ID ranges, payload conventions, Windows parity | frame shape still true, see [`client-bench/src/wire.h`](../../client-bench/src/wire.h); contradicts the 8-byte [`network-packet_header.md`](../unbuilt-specs-2026-05/network-packet_header.md) | parity P1–P6 and (A)–(D) |
| `docs/05-codegen.md` | `packets.json` schema and the generators | abandoned product; no codegen in this tree | the wire-offset rule, `:171-384` |
| `docs/06-test-strategy.md` | test pyramid, replay, fuzz, sanitizer matrix | contradicts [`engine-uring/doc/08-test-strategy.md`](../../engine-uring/doc/08-test-strategy.md) on the coverage gate, the TSan workaround and the compiler matrix (g++13/clang17 here, g++14/clang18 there) | replay and fuzz ownership, `:122-228` |
| `docs/07-ci.md` | CI for a product pinned to a library tag | abandoned product | the boundary checks, `:156-429` |
| `docs/08-architecture-pivot.md` | pivot reconciliation, v0 scaffold, seam backlog | contradicts [`server-uring/doc/10`](../../server-uring/doc/10-realtime-server-architecture.md) and stage B; see its banner | none |
| `wiki/README.md` | index of `wiki/` | abandoned product | none |
| `wiki/client/main.md` | scripted test client | abandoned product; [`client-bench/`](../../client-bench/) is the client that exists | none |
| `wiki/codegen/pipeline.md` | per-script generator specs | abandoned product | none beyond `docs/05` |
| `wiki/proto/packets.md` | the `packets.json` schema | abandoned product | none |
| `wiki/runtime/integration.md` | wiring onto `service`, `session`, `listener`, `task<T>` | contradicts [`server-uring/doc/10`](../../server-uring/doc/10-realtime-server-architecture.md): that API was never built | none |
| `wiki/server/dispatch.md` | runtime `packet_dispatcher` | abandoned product; the phase-2 pass chose a static per-opcode table ([`../2026-08-21-phase2-architecture-pass.md`](../2026-08-21-phase2-architecture-pass.md)) | none |
| `wiki/server/handlers.md` | concrete packet handlers | abandoned product | none |
| `wiki/server/lifecycle.md` | `server_lifecycle` over `service` / `listener` | contradicts [`server-uring/doc/10`](../../server-uring/doc/10-realtime-server-architecture.md) | none |
| `wiki/server/main.md` | process entry point | abandoned product; `server-uring/src/main.cpp` is the entry that exists | none |

## What this was

A game-server-style product built on the `iouring-net-lib` Linux io_uring
network library. This is the **product** half of the two-repo portfolio
split documented in
[`../2026-05-14-project-split.md`](../2026-05-14-project-split.md). The
library is consumed via `find_package(iouring_net)`, never via relative
`#include` into its source tree.

## Status

**v0 seam proof landed 2026-07-04.** The repo builds: CMake presets,
`find_package(iouring_net)` against a `~/.local` install, a
`server_core` static lib + thin `iouring_net-server` binary, and a
Catch2 test harness (8 tests green under ASan+UBSan via `make test`).

**Read [`docs/08-architecture-pivot.md`](docs/08-architecture-pivot.md)
first.** The library pivoted after docs 00–07 were written (no
coroutines; supervisor/acceptor/worker threads; per-worker io_uring;
SPSC copy-via-inbox; chat server v1 lives *inside* the lib repo). Per
the 2026-05-21 scope split, this repo is the **game-server product
repo**. Doc 08 records what of 00–07 survives, the testing
architecture as-built, and the seam backlog blocking runtime work.

```bash
# one-time: install the library
cmake -S ../iouring-net-lib -B ../iouring-net-lib/build/seam \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$HOME/.local \
      -DIOURING_NET_BUILD_TESTS=OFF -DIOURING_NET_BUILD_EXAMPLES=OFF
cmake --build ../iouring-net-lib/build/seam
cmake --install ../iouring-net-lib/build/seam

# then, in this repo
make test        # configure + build + ctest (default = ASan+UBSan)
make run         # build and run the server (--dry-run)
```

## Quick map

| Path                      | Purpose                                                              |
|---------------------------|----------------------------------------------------------------------|
| `docs/`                   | Cross-cutting architecture, build, codegen, test strategy            |
| `wiki/`                   | Per-source-file design specs (mirrors planned `src/` layout)         |
| (planned) `proto/`        | `packets.json` wire schema                                           |
| (planned) `codegen/`      | `rpc_gen.py`, `stub_gen.py`, `proxy_gen.py` — Linux ports            |
| (planned) `generated/`    | Codegen build outputs (gitignored)                                   |
| (planned) `server/`       | Server entry point + concrete packet handlers                        |
| (planned) `client/`       | Echo / test client                                                   |
| (planned) `tests/`        | Integration + E2E + replay tests                                     |

## Reading order

- **First-time reader:** [`docs/00-overview.md`](docs/00-overview.md) →
  [`docs/01-architecture.md`](docs/01-architecture.md) →
  [`docs/04-protocol.md`](docs/04-protocol.md).
- **CMake / install integrator:** [`docs/03-cmake.md`](docs/03-cmake.md).
- **Codegen contributor:** [`docs/05-codegen.md`](docs/05-codegen.md) →
  [`wiki/codegen/pipeline.md`](wiki/codegen/pipeline.md).
- **Test author:** [`docs/06-test-strategy.md`](docs/06-test-strategy.md).

## Toolchain

Identical to the library — C++20 locked, gcc 12+ / clang 14+, Ubuntu
22.04+ / Debian 12+ / RHEL 9+, kernel 5.19+ recommended. WSL2 is fine
for development. See
[`iouring-net-lib/docs/02-build-and-toolchain.md`](../../engine-uring/doc/02-build-and-toolchain.md)
for the authoritative version matrix; this repo's
[`docs/02-build-and-toolchain.md`](docs/02-build-and-toolchain.md)
records the product-specific additions (Python 3.10+ for codegen).

## License

TBD; will match the library.
