# AGENTS.md — the workspace map

How this repository is worked on by several agents at once without the
documents drifting apart. One orchestrator reads this file and the hub
documents; each workspace agent reads this file, its workspace's own
entry below, and nothing else unless its task names it.

## Workspaces

Each row is one agent's write set. Agents do not edit outside their row;
an edit needed elsewhere is written as a request in the agent's
disposition file and the orchestrator applies or forwards it.

| workspace | holds | convention | read first |
|---|---|---|---|
| `engine-uring/` | the primitive layer | `doc/<unit>.md` describes the built unit; when it and the header disagree, the header is right and the doc is fixed. Numbered guides describe what is built and what CI runs, not plans | `engine-uring/CLAUDE.md`, `engine-uring/doc/INDEX.md` |
| `server-uring/` | the product runtime | same unit-doc rule; `doc/10-realtime-server-architecture.md` is normative about shape and marks every section **built** / **planned (stage B)** / **later** | `server-uring/doc/INDEX.md`, `doc/10` |
| `server-epoll/` | the control group | measurement logic is frozen: a behaviour change voids every recorded run. Docs and comments move freely | `server-epoll/README.md` |
| `client-bench/` | the instrument | same freeze on measurement logic; `doc/INDEX.md` says what each unit owns and what it gets wrong | `client-bench/README.md`, `client-bench/doc/INDEX.md` |
| `result-notes/` | what was measured | a recorded number is corrected beside, never over: append `## Corrections (<date>)`. The index README may be rewritten | `result-notes/README.md` |
| `design-notes/` | why it is shaped this way | dated note bodies are never edited; only the YAML status block changes. Exceptions: repairing a moved link, formatting that changes no words | `design-notes/README.md` |
| root | `README.md`, this file, `.github/`, `scripts/` | the orchestrator's; carries the purpose statement once and links everything else | `README.md` |

## Hub documents

Consistency between these matters most; a leaf doc only has to match its
source unit.

1. `README.md` — the claim, the purpose statement (its only home), the layout, the status table.
2. `result-notes/README.md` — § *The control*: the one sentence naming what the io_uring server is measured against, and the index of every measurement.
3. `design-notes/README.md` — the journal: every note's status, successor, and what still holds. `check_status.py` enforces it.
4. `server-uring/doc/10-realtime-server-architecture.md` — the runtime shape, with built/planned/later markers.
5. `engine-uring/doc/INDEX.md`, `server-uring/doc/INDEX.md`, `client-bench/doc/INDEX.md` — one row per source unit.
6. `design-notes/2026-09-03-stage-b-the-io-uring-data-path.md` — the accepted build plan for the data path.

## Statements that live in exactly one place

| statement | home | everyone else |
|---|---|---|
| the purpose | `README.md`, first paragraph | links |
| the control group | `result-notes/README.md` § The control | quotes the sentence verbatim and links |
| the glossary (worker, acceptor, supervisor, LANDLORD, room, world, mesh) | `doc/10` § 3a | uses the words |
| kernel floor | engine primitives 5.19 (`scripts/kernel-probe.sh`); server-uring data path 6.0, 6.6 tested | states both with that split |
| test and unit counts | the component's INDEX / README | root README copies them |

## Checks

Run before claiming a documentation pass is done:

```bash
python3 -I scripts/doccheck.py          # links, § citations, unit-doc-per-source, counts
python3 -I design-notes/check_status.py # front matter vs journal
```

## How a documentation session runs

1. The orchestrator reads the hub documents and writes a short decisions
   file for the session: the rulings every agent must share (naming, which
   doc owns which statement, what counts as "built").
2. One agent per workspace, launched together, each with the decisions file
   and only its own findings. No two agents share a write set.
3. Each agent ends by writing a disposition: *fixed* (file:line, one line
   each), *left for the author* (decisions, not cleanups), *requests to
   other workspaces* (exact edits).
4. The orchestrator applies the cross-workspace requests, runs the checks,
   and records the pass as a dated note in `design-notes/`, with the
   dispositions condensed into it.

Reviews of documentation are dated notes like any other deliberation:
`design-notes/2026-09-02-design-notes-drift-review.md` and
`design-notes/2026-10-15-documentation-review.md`.
