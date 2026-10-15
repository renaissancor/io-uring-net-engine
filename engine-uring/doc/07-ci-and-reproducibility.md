# 07 — CI and reproducibility

What CI runs and how the build envelope stays *provable* over time.
Toolchain, dependency and kernel floors are owned by
[`02-build-and-toolchain.md`](02-build-and-toolchain.md). For local dev
install, see [`06-system-setup.md`](06-system-setup.md). For CMake-side
conventions, see [`05-cmake.md`](05-cmake.md).

---

## What CI runs

One workflow, the repository root's
[`.github/workflows/ci.yml`](../../.github/workflows/ci.yml). It runs on
push and pull request to `main` only (`ci.yml:3-7`). The jobs are
independent:

| Job | Runner | Build | Sanitizer | What it does |
|---|---|---|---|---|
| `engine-floor` (`ci.yml:18`) | Ubuntu 22.04 | `floor` preset: `g++-12`, Debug | ASan + UBSan | `setup.sh`, configure, build and `ctest --preset floor` for the engine only. liburing, fmt and Catch2 are below floor on 22.04, so all three are fetched. Emits `version-snapshot.txt` and uploads it as `version-snapshot-floor` (90 days). No install, no `server-uring`. |
| `engine-and-server` (`ci.yml:44`) | Ubuntu 24.04 | `-DCMAKE_BUILD_TYPE=Release`, runner's default compiler, no preset | none | Builds and tests the engine, installs it to `$PWD/prefix`, then configures, builds and tests `server-uring` against that prefix only. Then builds `server-epoll`'s `sds` variant against the same prefix (`ci.yml:67`). A header missing from the engine's `FILE_SET` fails here. |
| `concurrency-tsan` (`ci.yml:79`) | Ubuntu 24.04 | RelWithDebInfo, `-fsanitize=thread`, no preset | TSan | The same engine → prefix → `server-uring` round trip, under TSan. Both `ctest` runs are wrapped in `setarch "$(uname -m)" -R` (`ci.yml:96`, `:109`); see [`08-test-strategy.md`](08-test-strategy.md) § "TSan on Ubuntu 24.04". |
| `epoll-and-bench` (`ci.yml:112`) | Ubuntu 24.04 | `make -C server-epoll`, `make -C client-bench` | none | Builds the control group and the instrument. Runs nothing. |
| `docs` (`ci.yml:125`) | Ubuntu 24.04 | none | none | `scripts/doccheck.py` and `design-notes/check_status.py`. Added 2026-10-15. |

The floor job is the load-bearing one: a C++23 feature or a dependency
newer than its floor fails on `engine-floor` even when 24.04 builds
clean. Whether branch protection requires any of these jobs is a
repository setting, not in the tree: unverified.

**Not in CI:**

- No clang job. Every C++ job uses gcc (`g++-12` on the floor, the
  runner's default `c++` on 24.04; `ci.yml` does not pin that compiler,
  so its version is unverified).
- No ASan on the install round trip. ASan runs only in `engine-floor`,
  which does not install.
- The `default`, `tsan` and `release` presets. Only `floor` is used.
- `scripts/kernel-probe.sh`, `clang-tidy`, `clang-format`, `cppcheck`.
- The `.devcontainer/Dockerfile`. CI never builds it.
- Tests that need multishot accept/recv or kernel passthrough. The
  runner kernel is whatever GitHub provides; only `engine-floor`
  records it, in the snapshot.

### The engine's own `floor.yml` is inert

`engine-uring/.github/workflows/floor.yml` still exists and never runs.
GitHub reads workflows only from the repository root. When the engine
moved into this monorepo, its floor job was copied into the root
workflow as `engine-floor` (`ci.yml:9-13` says so). The file's own
comment, "Branch protection requires this job to pass", describes the
old standalone repository. Whether to delete it is the author's call.

---

## Reproducibility envelope

The io_uring stack has five independently-versioned axes: kernel,
glibc, libstdc++, liburing, and distro packages. Assumptions baked in
2026 rot silently by 2027. This section lists the artifacts that keep
the envelope *provable*, not remembered. Their contents are in the
files themselves; this guide does not copy them.

### 1. Pinned artifacts

- [`scripts/setup.sh`](../scripts/setup.sh) — distro-aware one-shot
  install for Ubuntu 22.04 / 24.04, Debian 12, Fedora 38+ and
  RHEL/Alma/Rocky 9. On 22.04 it adds the Kitware apt repo for CMake
  3.25+. CI runs the 22.04 and 24.04 branches; the others are untested.
- [`.devcontainer/Dockerfile`](../.devcontainer/Dockerfile) — the
  24.04 package set in one image. **It is not digest-pinned.** It says
  `FROM ubuntu:24.04`, a tag, with a `TODO(envelope-bump)` to pin a
  digest before the first release (`Dockerfile:3-11`). Until that
  lands, the same Dockerfile can produce a different image later.
- [`.devcontainer/devcontainer.json`](../.devcontainer/devcontainer.json)
  — builds that image with `--cap-add=SYS_PTRACE` and
  `seccomp=unconfined`, and runs `cmake --preset default && cmake
  --build --preset default` on create.

The intent is that `setup.sh` and the Dockerfile give the same
toolchain, so their snapshots match line for line except
`snapshot_emitted`. Nothing checks that. The package lists differ
today: `setup.sh`'s 24.04 branch installs `make`, the Dockerfile does
not (it installs `curl` instead).

**Envelope caveats:**

- **Container kernel ≠ container distro.** A container does not ship
  its own kernel. io_uring's ABI surface is the *host's* kernel, not
  the distro in `FROM`. The Dockerfile fixes glibc / libstdc++ /
  liburing headers; the kernel comes from whatever runs the container
  (host, GitHub Actions runner, WSL2). `version-snapshot.txt` records
  both, separately.
- **io_uring inside containers needs runtime checks, not extra caps.**
  io_uring itself does not require `SYS_ADMIN`. But it can be disabled
  by host policy (`/proc/sys/kernel/io_uring_disabled == 1`),
  rate-limited by `RLIMIT_MEMLOCK` for fixed buffers, or blocked by
  the container runtime's seccomp profile (some Docker / Kubernetes
  defaults block `io_uring_setup`). `scripts/kernel-probe.sh` checks
  the sysctl and the limits, and runs a real `io_uring_queue_init`; a
  seccomp or policy block shows as `DEGRADED`, or as a failure with
  `--strict`.
- **`SYS_PTRACE` + `seccomp=unconfined`** in `devcontainer.json` are
  for `gdb attach` and the sanitizers, not for io_uring itself.
  Production containers should not need either.
- **WSL2 kernel drift.** WSL2's kernel can change under you (Windows
  update, `wsl --update`). Historical defaults span 5.10 to 6.6+.
  `scripts/kernel-probe.sh` reports a kernel below the 5.19 engine
  floor as `NOT SATISFIED`. Nothing else enforces a kernel version.
  Do not assume a fixed WSL2 baseline.
- **glibc forward-compat is one-way.** A binary built in a 24.04
  container links against glibc 2.39 and *will not run* on a 22.04
  host (glibc 2.35). The snapshot records both the build host's glibc
  and the binary's actual minimum-required glibc symbol.

### 2. The floor job

Ubuntu 22.04 + `g++-12` + fetched dependencies for everything below
floor, as `engine-floor` in `ci.yml:18-38`. Without it, "works on 24.04"
silently rots into "doesn't work on 22.04" because nothing tests the
lower bound.

### 3. `version-snapshot.txt`

[`scripts/emit-snapshot.sh`](../scripts/emit-snapshot.sh) writes it.
CI runs it only in `engine-floor` (`ci.yml:33-34`) and uploads the result
as a 90-day artifact. `setup.sh` does not call it; locally, run it by
hand with `BUILD_DIR` set to a build directory. When a "broke between
version A and B" report arrives, binary-search the snapshots rather
than guess what changed.

`cmake/deps.cmake:102-104` writes the dependency tags into a sourceable
pins file in the build directory at configure time, and the script
sources it, so the fetched tags appear in the snapshot.

Fields: `host_kernel`, `build_glibc`, `min_glibc`, `libstdcxx` (version
and highest `GLIBCXX_*` ABI tag), `clang` (if installed), `stdlib`,
`liburing_pkg`, `liburing_so`, `fmt`, `catch2`, `tl_expected`, `gcc`,
`cmake`, `ninja`, `snapshot_emitted`.

Why each axis matters:

- **`host_kernel`** — io_uring opcode surface; *not* implied by the
  Dockerfile's `FROM`.
- **`build_glibc` vs. `min_glibc`** — forward-compat is one-way; a
  24.04-container build picks up newer glibc symbols and won't run on
  22.04 hosts. `min_glibc` from `objdump -T` on `iouring_net-test` is
  the *actual* runtime floor.
- **`libstdcxx` abi** — the highest `GLIBCXX_*` symbol the C++ stdlib
  *provides*, used to validate the build against the runtime ABI.
- **`liburing_pkg` vs. `liburing_so`** — the headers (compile-time)
  and `.so` (runtime) versions are independent axes; record both.

---

## The runtime probe

[`scripts/kernel-probe.sh`](../scripts/kernel-probe.sh) exists. It
prints the kernel version, `io_uring_disabled`, `RLIMIT_MEMLOCK` and
`RLIMIT_NOFILE`, and the liburing version; checks the 5.19 kernel floor
and the liburing 2.5 floor; and builds and runs a tiny
`io_uring_queue_init` program. It is the runtime complement to the
build-time envelope above. It does not check `IORING_FEAT_*` bits,
opcodes or per-op flags; that three-layer probe is planned, not built
([`02-build-and-toolchain.md`](02-build-and-toolchain.md) § "Three-layer
feature detection").
