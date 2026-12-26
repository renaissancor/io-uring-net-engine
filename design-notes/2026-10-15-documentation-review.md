---
status: accepted
note: the second documentation pass, six weeks after 2026-09-02's drift review; seven read-only reviews over every document, findings grouped into six root causes, fixes applied the same day by one agent per workspace, and the checks that now run in CI. Line numbers are as of commit c6a0a9d with the uncommitted doc/10 edit of that day applied
---
# 2026-10-15 — Documentation review: seven slices, six root causes, and what now enforces them

Six weeks after the drift review, the author asked for every document to be
read again and for the result to be a repository that several agents can work
in at once without the documents drifting apart. Seven read-only reviews ran
in parallel, each over one slice: the narrative spine (root README, the
journal, doc/10, the hypothesis and the four later design notes), the result
notes and the instrument against its source, the engine's docs against its
headers, the product server and the control group against their sources, the
May–September design notes and the unbuilt specs, the imported `game-server/`
set, and link integrity plus information architecture over all 114 files.
They produced about 230 cited findings. This note groups them, records what
was fixed the same day and by which workspace, lists what was left for the
author because it is a decision rather than a cleanup, and names the checks
that make the recurrence mechanical to catch.

Paths are relative to the repository root.

## 1. Six root causes

### 1.1 The data path never landed, and the documents kept saying it had

`server-uring/doc/10` described the acceptor owning listen/accept, the worker
owning fds and its own io_uring, a client state machine, a handoff protocol
and a packet loop, with no marker on any of them. `acceptor_engine.cpp` and
`worker_engine.cpp` are empty yield loops; no byte has crossed a socket in
`server-uring`; no io_uring call exists in it (§ 9 claimed the skeleton
already used `io_uring_peek_cqe`). The root README and `server-uring/README`
called the data path "the current work"; the last code commit to
`server-uring` is 2d1794b (2026-09-01) and every commit since is
`server-epoll`, the bench, or notes. The stage B note (accepted 2026-09-03)
promised doc/10 § 7 and § 12 status lines "in the same commit" as the
implementation; the implementation did not start, so the lines never
appeared. Phase 2's DECIDED items (`session_adopted`, the state renames, the
`S_ENTER_SELECTING` fold, kernel floor 6.0) were never applied, and stage B
silently overrode several others (multishot accept, `COOP_TASKRUN`, the SoA
session layout) without an `amended_by`.

**Fix shape.** doc/10 carries a **built / planned (stage B) / later** marker
under every section and the two promised status lines. The 08-21 notes gain
`amended_by: stage B`; phase 2's `note:` lists what stage B overrode, decided
and left undone. "Current work" is replaced by the planned-and-not-started
sentence everywhere.

### 1.2 Paths and names from before the 2026-08-31 moves

`app/mesh.h` (eleven living places; the file is `server-uring/src/mesh.h`),
`docs/` for `doc/` in five scripts, `.omc/wiki/…` in four docs and nine code
comments (the directory is gitignored and empty), `server-uring/docs/06`,
`server-uring/wiki/…`, `server-uring/generated/` (phantom paths into the
imported set), `NextProject.md`, `handoff.md`, "project memory", "Lock 7",
and the retired names SessionManager and WorldThread in nine living docs
although doc/10 § 3a retires them. The engine README said `sds::pipe` had
moved to the product; only `mesh.h` moved. `game-server/README.md` said its
links "have been repointed so they resolve"; eleven pointed at a directory
deleted the day after the import.

**Fix shape.** Every path repointed; the retired-term column of doc/10 § 3a
is now a denylist the checker applies to living docs; LANDLORD, which the
glossary listed as retired while `main.cpp`, `worker_ctl.h` and
`acceptor_ctl.h` still use it, is defined as live.

### 1.3 Guides written as plans, read as layout

`engine-uring/doc/07` described a four-job CI matrix with a clang job and an
ASan round trip; `.github/workflows/ci.yml` has four different jobs, no clang,
and a Release round trip. `08` described `tests/integration/`, `benchmarks/`,
a Windows replay test and `frame_view`; none exist. `02` and `04` listed a
`src/data_structure/`, `memory_pool`, `reactor`, `network/` tree. `05`'s
preset table disagreed with `CMakePresets.json` on `release` and `tsan` and
omitted `floor`. `00` defined Reactor / Service / Job queue for the May
architecture. The install script was copied into `07` and had drifted from
`scripts/setup.sh`. Three different statements of the unit-doc contract
coexisted ("source of truth, implement from the spec alone" / "the header is
right, not a specification" / "the binding spec the code must satisfy").

**Fix shape.** The guides describe what is built and what CI runs, plans
move under a "Planned, not built" heading with a link to the owning note or
are cut, `02` is the single owner of toolchain floors, `07` links the scripts
instead of embedding them, and one contract sentence is stated in INDEX,
TEMPLATE, the engine README and `design-notes/README`: *a `doc/<unit>.md`
describes the built unit; when it and the header disagree, the header is
right and the doc is fixed.*

### 1.4 Numbers and attributions not re-checked against the CSVs

The 09-01 GB/s column at 1024 B was computed with 1016 B per delivery, not
the stated 1028. Stage A cites "finding 7 of 2026-08-30" three times; that
note has six findings, the variance finding is 09-02's. Stage A's pass-1
void count, self-lag ranges and "three later cells" disagree with its CSV.
Both stage A and stage C attribute their 10k × high-L voids to the censored
gate; the CSV records thousands of server closes in those cells and the loss
gate runs first, so the attribution is unverified without the fleet logs.
Stage C uses the 0.4 ns/byte constant that 09-01 corrected to 0.55–0.57,
quotes its prediction as both 2.7 and 3.1 µs, and leaves two calibration
outliers unreported. An "8M/12-node row printed `[ OK ]` with self-lag 25 ms"
is cited in five places and exists in no table. P1's "falsified" rests on a
confound the note says it never closed.

**Fix shape.** Per rule, nothing is edited over: each note gains a dated
`## Corrections (2026-10-15)` section with the CSV evidence; verdicts stand
and the weaknesses are recorded as caveats. The undated baseline record that
`result-notes/README.md` mixed with its index moved into a dated note and
the README gained § *The control*.

### 1.5 Front matter true, `still_holds` and `amended_by` lagging

`check_status.py` printed `ok`, and every status word and successor was
right. But `still_holds` on six notes was partly false or incomplete: doc/10
and the 10-14 note lean on Parts 5, 1.5, 4.5 and 8 of the superseded 05-19
server-architecture note, whose `still_holds` named only Parts 1-2, 5.5 and
7; the 05-23 note claimed a rename "by the phase-2 pass" that was decided and
never applied; the portfolio note's `still_holds` quoted a line containing
"coroutines", rejected two days earlier; the unbuilt-specs README said
"never built" of a sync-primitives spec that is mostly built. The checker
itself could not parse the inline list form its own README showed, and
matched status words by substring.

**Fix shape.** Front matter corrected on fourteen notes; `note:` added to
the documented schema with the two body-edit exceptions (link repair,
formatting that changes no words); `check_status.py` parses flow lists,
validates keys, requires `still_holds` on superseded notes and checks the
journal date; a journal ordering rule for same-day notes is stated.

### 1.6 One statement, several homes

The control group was named two ways (the non-tick `batch` ladder in
`result-notes/README`; `batch` + `coalesce` in stage B and the 10-14 note),
and the root README sent readers to the old one as "the baseline the engine
must beat". The purpose statement appeared in five places, the kernel floor
in seven with two values, the verdict rules in three with different counts,
the repository layout in three, all different. The root README routed
readers to the frozen drift review as the map instead of the journal.

**Fix shape.** `AGENTS.md` at the root lists the statements that live in
exactly one place and the hub documents whose consistency matters; the
checker carries a headline-number registry that living docs must agree with
and that bans withdrawn values.

## 2. Dispositions by workspace

One agent per workspace, disjoint write sets, the same decisions file. Counts
are the agents' own (fixed / left for the author / requests to other
workspaces). Code diffs are comments only, except the one build fix.

| workspace | counts | what changed |
|---|---|---|
| root | — | README: layout row for the control group's real shape, the tick-budget paragraph and the control pointer, the 136× citation moved to the 08-17 note, the censored void added to the gate list, status rows (18 tests; primitives only; data path planned, not started), the build block, reading order → the journal and `AGENTS.md`. New `AGENTS.md`, root `CLAUDE.md`, this note |
| `server-uring` | 44 / 8 / 7 | doc/10: subject is server-uring; **built / planned / later** marker on every § 3–12 section; glossary names used in the body, LANDLORD live; `src/mesh.h`; § 3b boot order and thread lifecycle; § 4 keeps the invariant-3 paragraph with Part 5 and the 10-14 note § 5 / § 5.4 cited as a proposed note's optional extension, plus invariant 7 from the 09-01 disposition; § 7 and § 12 stage B status lines; § 9 wake decided, false `io_uring_peek_cqe` claim gone; one line that the 05-23 db-thread map is not v1. mesh.md, thread_ctl.md, session_record.md, INDEX.md (`landed`, depends, numbering, stage B link) corrected; README 18 tests and the probe paragraph; stale `app/`, wiki, "project memory", "Lock 7", "573 MiB" comments repointed or removed |
| `server-epoll` | 29 / 5 / 7 | README: real shape (`server.cpp` + `tick_logic.h`; `server_sds.cpp` as the sds control), which knobs each binary reads, defaults and exit conditions, protocol paragraph to stage B parity, the control sentence, 2M cell replaced by the 1.78 GB/s ceiling. New `doc/server.md` and `doc/tick_logic.md`. `server_sds.md`: same-knobs claim, 1028 B, line cites, 16.7 GiB recomputed, probe status. Comments: "single file", lesson locations, header plan, placeholder note names |
| `client-bench` | 26 / 3 / 3 | README: layout block complete, payload layout with `node_id`, five void reasons, the nonexistent "8M/12-node `[ OK ]`" example replaced by the real § 4 12M row, loss-gate known gap, `--size-mix` clamp, bucket diversity claim, counts. INDEX: numbers live in result-notes, mkcorpus flags not gates, ticksweep runs A and C, engine contract reworded. Comments: `traffic.h` path and 170× vs 136×, `c.rx`, `config.h` sentence, `chatcli.py` 20-byte blob and server-uring, `mkcorpus.py`, `ticksweep.py` |
| `result-notes` | 13 / 5 / 3 | README: § *The control*, every note indexed with a Corrections column, the 136× home named; the undated fleet baseline moved verbatim to `2026-08-17-epoll-baseline-fleet.md` (date from commits 2dfe667 / 80d5ef4, import 9259d70, provenance header). `## Corrections (2026-10-15)` appended to all seven dated notes: GB/s arithmetic, finding-7 citation, pass-1 counts, gate attributions marked unverified, constants, outliers, P1/P5 caveats, the phantom 8M row, A5's receive-side estimates |
| `design-notes` | 40 / 6 / 7 | front matter on 20 notes (still_holds narrowed or extended, `amended_by: stage B` on both 08-21 notes, phase-2 overrides listed, 05-23 rename never applied, caveats on the 10-14 notes); README schema adds `note:` and the two body-edit exceptions, journal rows corrected, same-day ordering rule; `check_status.py` parses flow lists, validates keys, requires `still_holds` on superseded notes, checks dates; unbuilt-specs README ("not built as specified", three built descendants, the four spec-vs-spec contradictions, names as links); game-server README per-file status table and the four still-cited parts, nine `network/` links repointed, docs/08 banner; the 10-14 note § 5.4 reordered as markdown only (words identical, verified by script) |
| `engine-uring` units | 30 / 9 / 4 | all 13 unit docs made true against their headers and reformatted to `TEMPLATE.md` (no "Done when" sections; the template's sections are the contract): `profiler_scope` (empty `summarize` gives 0; `cstr_hash_map` allocates with `new`; `save_*` silently no-op), `packet_pool` (release traps via a range check; the two uncaught cases named; review items 2/3/4 landed, 5/6/8 open), `cstr_hash_map` (`noexcept` → terminate), `malloc_vector` (iterator is not random-access), `static_vector`, `mutex` (no defer-lock; NORMAL mutexes do not trap), `atomic` (not used by `thread.h`), `ring_buffer` (unchecked `commit_*` overrun as a known defect; `ring_sync` members documented), `pipe`, `thread`, `expected`, `check`; INDEX dependency column from real `#include`s with a tier column, the "depends only upward" rule stated truthfully; the contract sentence in INDEX, TEMPLATE and `doc/README.md`; `src/sync/mutex.h` added to the install `FILE_SET` (needs the Docker build); stale `.omc/wiki` and `app/` comments in `packet_pool.h`, `ring_buffer.h`, `pipe.h` and `tests/CMakeLists.txt` |
| `engine-uring` guides | 9 files / 9 / 3 | `00`–`08` and the engine README describe what is built and what CI runs: dead paths and `.omc/wiki` cites gone; the May tree listings replaced by the real one; `01` maps to the `lnx::` and `sds::` units that exist; `02` owns the toolchain floors (kernel 5.19 for the primitives, 6.0 for the data path); `04` states its two self-contradictions as what the code does today and marks the naming rules the code does not follow; `05` presets from `CMakePresets.json`, the 12-header `FILE_SET` and the consumer's own `find_package` obligations; `07` the four real CI jobs, scripts linked not embedded, `floor.yml` marked inert; `08` the real test tree and the TSan job as landed; README: `sds::pipe` did not move, `src/mesh.h`, the contract sentence, primitives only. `CLAUDE.md` and the `docs/`→`doc/` script comments were finished by the orchestrator |
| checker | — | `scripts/doccheck.py` + `scripts/doccheck/`, `numbers.json`, `allowlist.txt`, the `docs` CI job (§ 4) |

## 3. Left for the author

Decisions, not cleanups. Each is recorded where it arose (the component's
doc or this note) and nothing was changed pending the answer.

**Measurement code** (any change voids comparability with recorded runs):
- `client-bench/src/traffic.cpp:331`: a connection that dies on a failed send is not counted toward the 0.5 % loss gate. Count it, or keep the documented gap.
- `--size-mix` 1000-byte class is silently clamped to 988. Change the class, warn, or keep it documented.
- `server-epoll`: non-numeric `CHAT_MAX_CONNS` parses as 0 and refuses all; `epoll_pwait2` has no fallback; `CHAT_TICK_HZ` outside 1..1e9 ticks every iteration. Fix, or keep as known defects.

**Measurements that need the fleet logs** (unverified in the Corrections):
- Which gate voided stage A's 10k × L ≥ 30 cells and stage C's 10k × 100 cells. The notes say censored p99; the CSVs show server closes (loss runs first) and a blank lag column.
- Whether to recompute the 09-01 table with 1028 B in a new dated note (the 1.78 GB/s headline does not move), and whether to close the confound behind P1's "falsified".
- Whether `2026-08-17` is the right date on the moved fleet baseline.

**Runtime design** (before stage B step 2):
- No worker→acceptor confirmation message exists, so `assigning → in_world` is unreachable. Add the message or drop the two states.
- Who creates the listen socket: 06-06 says the supervisor, stage B § 4 is silent.
- Phase 2's `S_ENTER_SELECTING` fold and state renames: apply now or with the product protocol.
- `roster::k_mesh_edge_count` is unused: add the promised `static_assert` or delete it.
- Rename the remaining "SessionManager" in server-uring header comments to acceptor, or declare it an alias.

**CI and build**:
- `engine-uring/CMakeLists.txt` now installs `src/sync/mutex.h`; this Mac cannot compile it. Verify in Docker ubuntu:24.04 before committing.
- No ASan/UBSan or floor-toolchain job builds server-uring; CI never runs `server-sds`. Add jobs, or keep the docs saying so.
- `engine-uring/.github/workflows/floor.yml` is inert; delete it or keep it as a record.
- Whether a clang job is wanted (the guides said one existed).

**Conventions**:
- Private-member and constant naming: `04-coding-style.md` says `_snake_case` and SCREAMING_SNAKE; `.clang-tidy` and part of the code say trailing `_` and `k_lower`. Pick one; the counts are in the engine-guides disposition.
- `.clang-tidy`'s header filter matches no file and names rejected `iouring_net::mem::xnew` functions.
- `engine-uring/doc/00-overview.md`: rewritten as-built here; moving it whole to the unbuilt specs as the May plan remains the alternative.
- The docs/08 banner shifts that file's line numbers, which the drift review cites; accept, or move the banner to the end.
- `check_status.py` could also require that every journal row links an existing note.
- `profiler_scope.cpp` uses `assert`, `std::ofstream` and `std::string` against the style rule: port it, or record it as an accepted exception in `04`.
- `ring_buffer::commit_enqueue/commit_dequeue` do not check `k`: add an `LNX_CHECK`, or keep the known-defect line.
- `packet_pool`: debug-only double-release and alignment checks (review items 6 and 8), or close them as accepted risk.
- `mutex` uses default attributes: `PTHREAD_MUTEX_ERRORCHECK` in debug builds, or keep NORMAL as documented.
- `src/_placeholder.cpp` is removable (needs the Docker build to confirm).
- `engine-uring/doc/README.md` and `doc/INDEX.md` are still two routers; merging README into INDEX and leaving a pointer was proposed and not done.
- `CMakePresets.json` labels `release` as "-O2"; the build is -O3. Fix the label or set -O2.
- The devcontainer Dockerfile lacks `make`, which the Makefile and the liburing fallback need.

## 4. What enforces it now

- `AGENTS.md` — the workspace map: one write set per agent, the hub
  documents, the statements with one home, and how a documentation session
  runs (decisions file, parallel workspace agents, disposition files, a dated
  note like this one).
- `scripts/doccheck.py` — links and anchors, backticked repo paths, section
  citations against headings and list items, one doc per source unit, the
  headline-number registry (`scripts/doccheck/numbers.json`) and the retired-
  term denylist. Living docs fail; dated notes and the imported sets are
  reported only. Run by the `docs` job in `.github/workflows/ci.yml`.
- `design-notes/check_status.py` — front matter against the journal, now
  also run in CI.

## 5. Rejected

- **Renumbering the guides** so `server-uring/doc` does not start at 10.
  Immutable notes link the current paths; the scheme is explained instead
  (engine INDEX, server-uring INDEX).
- **Moving `engine-uring/doc/00-overview.md` to the unbuilt specs** as the
  May plan it mostly is. Rewritten as-built instead; the move stays an option
  (§ 3).
- **Collapsing or deleting `design-notes/game-server/`.** Four of its parts
  are still cited by living docs as the only record of a decision (protocol
  parity preconditions, the wire-offset codec rule, the boundary-enforcement
  checks, replay/fuzz ownership). It stays intact with a per-file status
  table.
- **Fixing measurement code** where a doc exposed a defect (the send-failure
  loss accounting in `traffic.cpp:331`, the clamped `--size-mix` class).
  Either change voids comparability with recorded runs; both are documented
  as known gaps and listed in § 3.

## Rationale links

- [`2026-09-02-design-notes-drift-review.md`](2026-09-02-design-notes-drift-review.md)
  — the first pass; its § 8 "still open" list is closed or carried here.
- [`2026-09-03-stage-b-the-io-uring-data-path.md`](2026-09-03-stage-b-the-io-uring-data-path.md)
  — the accepted plan whose non-start explains § 1.1.
- [`../AGENTS.md`](../AGENTS.md), [`../scripts/doccheck.py`](../scripts/doccheck.py)
  — § 4.
