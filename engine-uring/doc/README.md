# `doc/` — project guides + per-unit code docs

This file indexes the **project-level guides** at `doc/` root. The
**per-unit docs** live under `doc/<category>/` mirroring `src/` 1:1, and
[`INDEX.md`](INDEX.md) is their code map. Their contract: a doc/<unit>.md
describes the built unit; when it and the header disagree, the header is
right and the doc is fixed. The *why*, and anything that describes code not
yet or never built, is dated deliberation in
[`../../design-notes/`](../../design-notes/).

## What each guide covers

| File                                        | Audience              | Subject                                                                                                |
|---------------------------------------------|-----------------------|--------------------------------------------------------------------------------------------------------|
| [`00-overview.md`](00-overview.md)          | everyone, first       | Scope, layered subsystem map, design tenets, non-goals, glossary.                                      |
| [`01-windows-to-linux-mapping.md`](01-windows-to-linux-mapping.md) | porters from IOCP/Win32 | Master Win32 → Linux/POSIX API mapping (`SLIST`, `WaitForSingleObject`, `WSARecv`, `IOCP`, …).     |
| [`02-build-and-toolchain.md`](02-build-and-toolchain.md) | design reader   | Language standard, kernel requirements, dependency floors, repo layout. *What* we build against.       |
| [`04-coding-style.md`](04-coding-style.md)  | implementor           | Naming, error model, namespace tiers, project type aliases (`expected` / `unexpected`), header conventions. |
| [`05-cmake.md`](05-cmake.md)                | implementor           | CMake target shape, warning set, sanitizer presets, `cmake/deps.cmake` resolution pattern.             |
| [`06-system-setup.md`](06-system-setup.md)  | new contributor       | Distro-specific install runbook, smoke tests, kernel sanity check.                                     |
| [`07-ci-and-reproducibility.md`](07-ci-and-reproducibility.md) | release engineer | CI matrix, floor job, Dockerfile, devcontainer, `version-snapshot.txt`.                            |
| [`08-test-strategy.md`](08-test-strategy.md) | test author          | Test pyramid, per-subsystem coverage targets, sanitizer policy, wire-format parity test.              |

**Numbering.** The guides are numbered 00 to 08. The `03-` slot is empty on
purpose: an earlier `03-second-pass-findings.md` retrospective was folded
into the active docs and dropped (the journal is preserved in git history).
The series continues outside this directory: 09 (project split) became
[`2026-05-14-project-split.md`](../../design-notes/2026-05-14-project-split.md),
and 10 is the runtime architecture in server-uring. This paragraph is the
one place the numbering is explained.

**See also**, outside this directory:
[`10-realtime-server-architecture.md`](../../server-uring/doc/10-realtime-server-architecture.md)
(runtime shape, thread roles, ownership invariants, client state machine)
and
[`2026-05-14-project-split.md`](../../design-notes/2026-05-14-project-split.md)
(the two-repo library/product split, later rejected for the monorepo; a
dated note, historical).

## Suggested reading order

- **Reading a unit:** `INDEX.md` → the unit's `doc/<path>.md` → its header.
- **First-time reader:** `00` → server-uring's `10` → `01` → `04`. After
  that you can read any per-unit doc independently.
- **Setting up a dev box:** `06` → `02` (kernel section) → `05`.
- **Touching CI / release:** `07` → `02` (kernel section) → `05`.
- **Writing a test:** `08` → the relevant per-unit doc.
