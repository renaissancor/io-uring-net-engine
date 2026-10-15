# 08 — Test strategy

What is tested, at which level, with which tools, and what CI runs. The
bar: every unit in this library has a test that locks its behaviour
under the conditions it will face, concurrency code passes TSan, and
memory code passes ASan. Where a unit falls short of that bar, the
table below says so.

---

## Test layout

All engine tests build into one executable, `iouring_net-test`
(`tests/CMakeLists.txt`). `catch_discover_tests` registers each Catch2
`TEST_CASE` as its own CTest test: 96 in total.

```
tests/
├── CMakeLists.txt
├── smoke_test.cpp                 toolchain smoke: C++20, fmt, expected, types, liburing
├── sync/        atomic_test.cpp  mutex_test.cpp
├── sds/         ring_buffer_test.cpp  static_vector_test.cpp
│                malloc_vector_test.cpp  cstr_hash_map_test.cpp
├── memory/      packet_pool_test.cpp
├── runtime/     thread_test.cpp
├── diagnostic/  profiler_scope_test.cpp
└── net/         echo_smoke_test.cpp   io_uring echo over loopback
```

The category folders follow `src/`. Not every unit has its own file
(see the table). There is no `tests/integration/`, no fixture
directory and no `benchmarks/`.

Test code may use the STL as the oracle; see
[`04-coding-style.md`](04-coding-style.md) § "Tests are exempt, on
purpose".

---

## Levels

| Level | What exists | Tool |
|---|---|---|
| Unit | one file per tested primitive, 88 test cases | Catch2 v3 |
| Toolchain smoke | `smoke_test.cpp`, 5 test cases | Catch2 v3 |
| Loopback transport smoke | `net/echo_smoke_test.cpp`, 1 test case: an `io_uring` echo server on an `lnx::thread`, 1000 messages from a client on the test thread | Catch2 v3 + liburing |

There are no component, integration or wire-parity levels in the
engine. The runtime's tests live in `server-uring` (below).

---

## Coverage, per unit

The thirteen units of [`INDEX.md`](INDEX.md), plus the two smoke files.

| Unit | Test file | Cases | Notes |
|---|---|---|---|
| `types` | `smoke_test.cpp` | 1 | "project scalar type aliases" |
| `check` | none of its own | — | trap paths are exercised by the two `packet_pool` trap tests, which fork and expect the child to die |
| `error/expected` | `smoke_test.cpp` | 1 | "project expected alias" |
| `sync/atomic` | `sync/atomic_test.cpp` | 6 | |
| `sync/mutex` | `sync/mutex_test.cpp` | 11 | |
| `sds/ring_buffer` | `sds/ring_buffer_test.cpp` | 19 | checked against a `std::deque` model; includes `spsc` cases |
| `sds/pipe` | none in the engine | — | an alias of `ring_buffer<N, ring_sync::spsc>`; cross-thread use is tested by `server-uring/tests/mesh_test.cpp` |
| `sds/static_vector` | `sds/static_vector_test.cpp` | 8 | |
| `sds/malloc_vector` | `sds/malloc_vector_test.cpp` | 9 | |
| `sds/cstr_hash_map` | `sds/cstr_hash_map_test.cpp` | 13 | checked against `std::unordered_map` |
| `memory/packet_pool` | `memory/packet_pool_test.cpp` | 7 | two trap tests via `fork` |
| `runtime/thread` | `runtime/thread_test.cpp` | 9 | |
| `diagnostic/profiler_scope` | `diagnostic/profiler_scope_test.cpp` | 8 | |
| toolchain smoke | `smoke_test.cpp` | 3 more | C++20 ranges + `std::jthread`, fmt 10, liburing queue init/exit |
| transport smoke | `net/echo_smoke_test.cpp` | 1 | |

Each unit doc's "Test plan" section names the cases that prove it.

**`server-uring`'s tests** (mesh framing, session table, worker
skeleton) are listed in
[`../../server-uring/doc/INDEX.md`](../../server-uring/doc/INDEX.md) and
its unit docs. They run in CI against the installed engine (see
[`07-ci-and-reproducibility.md`](07-ci-and-reproducibility.md)).

### Planned, not built

- **Runtime milestone tests** for the acceptor → worker handoff, room
  chat, and mesh ordering, tied to the first milestone in
  [`../../server-uring/doc/10-realtime-server-architecture.md`](../../server-uring/doc/10-realtime-server-architecture.md)
  § 5 and § 7. They belong to `server-uring`.
- **Packet dispatch, handler-table and codec tests** are product-side.
  The imported design is
  [`../../design-notes/game-server/docs/06-test-strategy.md`](../../design-notes/game-server/docs/06-test-strategy.md)
  § "Layer 1 — unit". The engine has no framing unit, so its tests stop
  at the byte containers.
- **Tests for the unbuilt May 2026 units** (memory pool, object pool,
  serial buffer, lock-free stack, deadlock profiler, leak tracker,
  reactor, session, listener, packet framing, job queue). Their specs
  in [`../../design-notes/unbuilt-specs-2026-05/`](../../design-notes/unbuilt-specs-2026-05/)
  carry their own test plans.

---

## Wire-format parity (planned, not built)

The plan is a header-normalized trace replay against the Windows
reference: capture reference packet streams, convert each 3-byte
`[0x89][u8 size][u8 type]` header to the 4-byte `[u16 size][u16 id]`
form, replay, and compare the decoded payload bytes. Parity is a
payload-byte claim, not a frame-byte claim, and "strip 0x89" is not
enough: a bare strip leaves `[u8 size][u8 type]`, which a 4-byte
deframer misreads as `u16 size = (type << 8) | size`.

```
windows:  0x89 | u8 payload_size | u8 type | payload[payload_size]
linux:    u16 total_size (= payload_size + 4) | u16 id (= type) | payload[payload_size]
```

No fixtures, normalizer or replay test exist. The design is in
[`../../design-notes/game-server/docs/06-test-strategy.md`](../../design-notes/game-server/docs/06-test-strategy.md)
§ "Cross-platform replay (the parity proof)" and
[`../../design-notes/game-server/docs/04-protocol.md`](../../design-notes/game-server/docs/04-protocol.md)
§ "Parity with the Windows reference". The 4-byte header the servers
speak today is defined in
[`../../client-bench/src/wire.h`](../../client-bench/src/wire.h).

---

## Sanitizers

| Sanitizer | Where it runs | Notes |
|---|---|---|
| ASan + UBSan | CI `engine-floor` only: engine tests, `g++-12`, Debug (`floor` preset). Locally: the `default` preset | Not on the install round trip; `engine-and-server` has no sanitizer |
| TSan | CI `concurrency-tsan`: engine and `server-uring` tests over the install-prefix round trip, under `setarch -R`. Locally: the `tsan` preset | |
| MSan | nowhere | would need an instrumented libc++ |
| Valgrind | manual | slow; ASan covers the common cases |

ASan and TSan cannot link into one binary, which is why TSan is its own
job (`ci.yml:69-78` explains this). The ASan job and the TSan job differ
in more than the sanitizer: the ASan job is the 22.04 floor build and
does no install.

For ptrace/sandboxed environments where LeakSanitizer cannot attach,
`ctest --preset default` already sets `LSAN_OPTIONS=detect_leaks=0`.
Use `ctest --preset default-lsan` when strict leak checks are available.

---

## TSan on Ubuntu 24.04 (and other high-ASLR kernels)

ThreadSanitizer hardcodes its address-space layout at link time. On
Ubuntu 24.04 the kernel default is `vm.mmap_rnd_bits=32` (32 bits of
ASLR entropy), which can place mmap regions outside TSan's reserved
ranges. The binary then aborts on first run with:

```
FATAL: ThreadSanitizer: unexpected memory mapping 0x<addr>-0x<addr>
```

This is **not a project bug** — it's a kernel-config / TSan-design
mismatch documented upstream. Two workarounds:

```bash
# Per-process — no root, no global state change. Recommended for ctest.
setarch "$(uname -m)" -R ctest --preset tsan

# Or system-wide — requires root, lasts until reboot:
sudo sysctl -w vm.mmap_rnd_bits=28
```

CI uses the first form: `concurrency-tsan` wraps both `ctest` runs in
`setarch "$(uname -m)" -R` (`ci.yml:96`, `:109`).

`tests/CMakeLists.txt` uses `catch_discover_tests(... DISCOVERY_MODE
PRE_TEST ...)`, so test discovery runs the binary at `ctest` time, not
at build time. Without it, the build-time discovery run would hit the
TSan abort and the build would fail. CMake 3.29's `TEST_LAUNCHER` would
let the build auto-prefix every test with `setarch -R`; until 3.29 is
the floor, the prefix is written by hand.

The same call passes `EXTRA_ARGS --allow-running-no-tests`, which stops
Catch2 v3 from failing a run that executes zero test cases. Why the
project needs it is not recorded: unverified. It is not what lets the
liburing smoke test pass under a host policy block; that test does so
itself, with `SUCCEED(...)` (`smoke_test.cpp:89`).

---

## TSan policy

- Every concurrent test must pass under TSan.
- There is no suppressions file and no suppression is in use. If a
  third-party false positive ever needs one, it goes in a project-level
  suppressions file. Project code does not get suppressions — fix the
  race or remove the test.
- The TSan-fragile code today is the SPSC `sds::ring_buffer` /
  `sds::pipe` cursors and `server-uring`'s `thread_ctl` state CAS.
  Annotate with explicit memory orders, and keep them under the TSan
  job.

---

## Fuzzing (planned, not built)

There is no fuzz harness. The engine has no framing function to fuzz.
The product-side deframer harness is designed in
[`../../design-notes/game-server/docs/06-test-strategy.md`](../../design-notes/game-server/docs/06-test-strategy.md)
§ "Fuzz harness". Codec fuzzing, if it is built, is product-side too.

---

## Open questions

1. **Network-level integration tests in CI.** Loopback (`127.0.0.1`)
   tests are reliable on the GitHub runner, as the echo smoke shows.
   Multi-host tests (NIC offload, RSS-aware listener) need dedicated
   hardware.
2. **Stress test duration.** No stress test exists. If one lands: a
   short variant per PR, a long one on a schedule.
3. **Property-based testing.** `rapidcheck` integrates with Catch2. The
   ring buffer and hash map are already checked against STL models by
   hand.
4. **Coverage gates.** None. Thoroughness is judged by the per-unit
   table above, not by line coverage.
