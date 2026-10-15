# 10 — Realtime Server Architecture

The binding description of the runtime shape: what the threads are, what
each owns, and the invariants the code must satisfy. Revised whenever the code
moves; when the two disagree, one of them is a bug. Dated deliberation lives
under [`../../design-notes/`](../../design-notes/); each built unit is
described in [`INDEX.md`](INDEX.md) and its `doc/<unit>.md`.

This document is normative about **shape**. Each section from § 3 on carries a
status marker: **built** (the code exists and matches), **planned (stage B,
2026-09-03)** (the shape the code must take when the data path lands; no code
yet), or **later** (out of scope for the current pass). The accepted build
plan for the data path is
[`../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md).

---

## 1. Project identity

`server-uring` is the product: a **Linux-native C++20 realtime interaction
server for MMO/RTS-style workloads**, built on the `engine-uring` library. It
keeps session I/O, packet parsing, and authoritative world-state mutation on
the same owner thread so per-interaction latency is predictable. The owner-
thread runtime (roles, mesh, authority table) lives in `server-uring/src`;
the engine supplies the primitives it is built from.

The first visible demo is **room-based chat**. That is a testbed for the
room model (§ 3a), not the ceiling of the architecture.

The repository's purpose is stated once, in the root
[`README.md`](../../README.md).

## 2. Why C++ / Linux / io_uring

The decisive reason is **realtime interaction latency**, not raw throughput:
packet-to-state-mutation latency, tail latency, and per-tick predictability,
with direct control over memory, syscalls, wakeups, and ownership boundaries.

- **C++** — direct control over the packet-to-state-mutation path, memory
  layout, wakeups, and per-tick behavior.
- **io_uring** — a Linux-native completion path that fuses into the owner
  thread's event loop, cutting syscall/wakeup/buffer-movement overhead.
- **worker owns fd + room/world state** — recv completion → commit bytes →
  parse frame → execute handler → mutate authoritative state, all on one thread.
- **SPSC message passing** — cross-thread coordination with no mutex and no
  shared mutable state on the hot path.

Kernel floor. The engine primitives need 5.19, which is what the engine's
kernel probe enforces. The stage B data path (multishot recv into a provided
buffer ring) needs 6.0, per the phase-2 decision in
[`../../design-notes/2026-08-21-phase2-architecture-pass.md`](../../design-notes/2026-08-21-phase2-architecture-pass.md);
6.6 is the tested box.

## 3. Thread roles

**Status: built** for the roles, their boot, and the mesh wiring.
**Planned (stage B, 2026-09-03)** for everything each role owns at runtime.
The data path is not built. `acceptor_engine` and `worker_engine` are empty
loops today: each bumps a heartbeat and yields until stopped
(`src/acceptor_engine.cpp:43-47`, `src/worker_engine.cpp:43-47`). There is
no listen socket, no session fd, and no io_uring call in `server-uring/src`.

```
Supervisor (main)
  sole spawner; owns config + mesh pipes + thread control blocks (its
  LANDLORD role); sigwait + ordered shutdown. Never runs an engine.
  (src/main.cpp)

Acceptor
  owns listen/accept; mints session_id + generation; fake-auths guest
  sessions; owns the session_id -> state/owner authority map; hands the fd to
  a worker; receives session_closed back.  (acceptor_ctl / acceptor_engine)

Worker
  owns active session fds, per-session recv/send rings, rooms/realtime state,
  and its own io_uring; parses packets and executes handlers in-thread.
  (worker_ctl / worker_engine)

logger  — later. One SPSC queue per producer; never blocks a worker.
db/auth — later. Ticket validation off the hot path.
```

v1 boots **three roles, one worker** by default. The worker count is a
compile-time knob (`k_worker_count` in `src/roster.h`, 1..8;
`-DIOURING_NET_WORKER_COUNT=N`) so a worker-count sweep is cheap to build, but
nothing in the data path is multi-worker yet: rooms live on worker 0. World
migration, DB auth, and the logger thread are later passes.

### 3a. Glossary

**Status: built.** These are the names the code and this document use.

Earlier notes used several words for the same things. The words this document
uses, and what the older ones map to:

| here | means | older names, retired |
|---|---|---|
| **worker** | the thread that owns session fds, their rings, their rooms, and its own io_uring; parses and executes in-thread | content thread, WorldThread, strand, "channel" as a thread (May 2026) |
| **acceptor** | the thread that owns listen/accept, mints session ids, and holds the `session_id → owner` authority map | SessionManager, accept/gateway thread, lobby |
| **supervisor** | the main thread: spawns, wires the mesh, waits on signals, orders shutdown | — |
| **LANDLORD** | the supervisor in its allocation role: owns every arena and ctl block. Live in `src/main.cpp:10`, `:70`, `src/worker_ctl.h:32`, `src/acceptor_ctl.h:33` | — |
| **room** | the unit of interaction whose state exactly one worker mutates; a worker hosts many | channel (as a room), interaction unit, InteractionSpace, zone |
| **world** | not defined yet. Where it appears below it means "the set of rooms a worker owns"; world migration is a later pass | — |
| **mesh** | the SPSC byte pipes between roles, framed by `src/mesh.h` | spsc_mailbox (retired code), inbox |

Two lifecycles, two enums. A **thread** moves through `state`
(`src/thread_ctl.h:27-32`, § 3b). A **session**, as the acceptor sees it,
moves through `session_state` (`src/session_record.h:21-27`): `accepted`
(fd accepted, id minted), `assigning` (`adopt_session` posted, awaiting
confirmation), `in_world` (worker owns the fd and the session has entered a
room), `disconnecting`, `closed` (slot free). The enum and the table that
writes it are built; nothing drives them yet.

**Known gap.** The mesh vocabulary has no worker → acceptor confirmation
message (`src/message.h:22-26` has only `adopt_session`, `session_closed`,
`stop`). `session_table::mark_in_world` exists (`src/session_table.h:56-57`)
but no message can trigger it, so a session can never reach `in_world`
through the mesh. The data path either adds the message or drops the state.

### 3b. Boot order and thread lifecycle

**Status: built.** `src/main.cpp`, described step by step in
[`main.md`](main.md); the lifecycle is [`thread_ctl.md`](thread_ctl.md).

Boot, in order:

1. The supervisor installs its role token and names itself `main`.
2. It blocks `SIGINT` and `SIGTERM` before any thread exists, so every
   spawned thread inherits the mask and only the supervisor sees them.
3. It constructs `config`.
4. LANDLORD: it constructs every mesh pipe and the worker table as locals of
   its own frame, before any thread that can see them, and wires each
   worker's pipes.
5. It starts every worker, then waits until each one publishes `running`.
6. It constructs the acceptor, wires all of its edges, starts it, and waits
   for `running`. The producer comes online after its consumers.
7. It waits in `sigwait`.
8. Shutdown is the reverse of boot. The acceptor is stopped and joined
   first. Then every worker is asked to stop, then every worker is joined.

No step creates a listen socket yet. The 2026-06-06 boot order had the
supervisor create it; stage B § 4 has the acceptor accept on it without
saying who creates it.

Thread lifecycle, four states (`src/thread_ctl.h:27-32`):

```
starting --(trampoline CAS)--> running --(request_stop)--> draining --(owner)--> stopped
    \______________________(request_stop)________________/
```

- `starting` is the constructor default. The trampoline CAS-promotes it to
  `running`; if `request_stop()` got there first, the thread skips its loop
  and publishes `stopped` directly.
- `request_stop()` moves `starting` or `running` to `draining`. It is
  idempotent.
- Only the owning thread writes `stopped`. `join()` traps if the thread
  exited without it.

## 4. Ownership invariants (non-negotiable)

**Status:** invariant 4 is **built** (the mesh exists and is the only
cross-thread channel). Invariants 1, 2, 3, 5 and 7 are **planned (stage B,
2026-09-03)**: there is no session fd, room, or handler in `server-uring/src`
yet, so nothing exercises them. Invariant 6 holds by absence.

1. One TCP session fd has exactly one owner thread at a time.
2. One room's state is mutated by exactly one owner thread.
3. The worker that owns a session dequeues its packets and runs the handler in
   that same thread — no "parse on thread A, execute on thread B" split.
4. Cross-thread communication is message passing through SPSC byte pipes
   (`sds::pipe`, framed by `src/mesh.h`), never shared mutable state on the
   hot path.
5. Gameplay/chat packets are valid only **after** `S_ENTER_WORLD_OK`.
6. DB/auth/security are deferred; v1 uses a fake guest identity.
7. A mesh frame carrying an fd owns that fd. A producer whose post fails
   closes it. A consumer that dequeues it becomes its owner. A consumer
   entering drain consumes its inbound pipes to empty before publishing
   `stopped`. This is item 2 of
   [`../../design-notes/2026-08-21-architecture-review.md`](../../design-notes/2026-08-21-architecture-review.md),
   left for this section by
   [`../../design-notes/2026-09-01-architecture-review-disposition.md`](../../design-notes/2026-09-01-architecture-review-disposition.md).
   No fd is posted today, and the worker's drain phase is empty
   (`src/worker_engine.cpp:49-51`); the drain logic lands with the data path.

**Invariant 3 has two reasons.** The per-packet cost of a split (100–300 ns,
winning only past ~500 ns of parsing) is costed in
[`2026-05-19-server-architecture.md`](../../design-notes/2026-05-19-server-architecture.md)
Part 5. That note is superseded; Part 5 is added to its `still_holds` in the
2026-10-15 design-notes pass. The second reason is the tick cut, and it is
this document's own argument. A split puts a second scheduling point
between the kernel completion and the cut: input still in the I/O thread's
pipeline when the executing thread takes its cut slips a full tick. It
always slips if the two stages are tick-pipelined, and under load if they
are not. A lock-free queue makes the hop cheap. It does nothing about when
the consumer drains it. The owner drains its CQEs and runs the tick in
sequence, so there is one cut.

v1 has no cross-worker input. Today's mesh carries only adopt and close
(§ 7). Input crossing workers over the mesh, and meeting the receiving
worker's cut, appears only in the optional seamless-world extension of
[`2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md`](../../design-notes/2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md)
§ 5.4. That note is `proposed`, and
`2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md` § 5.4 itself
calls the case "not the engine's to build". § 5 of the same note explains why the mesh stays off
io_uring. Neither section discusses the tick cut. Neither is v1.

The acceptor stays authoritative for `session_id -> state` and
`session_id -> owner` even after handoff. **Authority is the mapping, not the
I/O** — it does not keep fd read/write ownership once a worker adopts the fd.

The db-thread account → worker map of
[`../../design-notes/2026-05-23-session-account-data-model.md`](../../design-notes/2026-05-23-session-account-data-model.md)
(locked item 6, the db thread's `account_binding_map`) is not part of v1. The acceptor's `session_table` is the only
authority map.

## 5. First three-thread milestone

**Status: planned (stage B, 2026-09-03).** Stage B reaches it with the study
protocol of `server-epoll`, not the product protocol of § 6–7.

Supervisor + one acceptor + one worker carrying a single client through
connect → room select → chat → disconnect, with the acceptor's authority
map staying correct throughout.

What is tested today: `tests/mesh_test.cpp` covers mesh framing,
`tests/session_table_test.cpp` covers the authority map, and
`tests/worker_ctl_skeleton_test.cpp` covers one worker's lifecycle.
`main.cpp` is not linked into the test binary, so the boot spine is exercised
only by running `uring-server`. There is no handoff path to test: nothing
posts `adopt_session` today. The end-to-end client path waits on the data
path (§ 7–8).

## 6. V1 client state machine

**Status: later.** Stage B § 1 defers the product protocol this state
machine belongs to. The acceptor-side `session_state` that exists today is a
different enum (§ 3a).

```
Connected  -> SelectingWorld -> InWorld -> Disconnected
                                    ^
                            (Transferring: later — world migration)
```

- **Connected** — worker has adopted the fd; may send `S_WELCOME` /
  `S_ENTER_SELECTING`.
- **SelectingWorld** — worker awaits `C_SELECT_ROOM`.
- **InWorld** — worker emitted `S_ENTER_WORLD_OK`; chat/gameplay now legal.
- **Disconnected** — fd released; worker posts `session_closed` to the acceptor.

## 7. V1 session handoff protocol

**Status:** the mesh vocabulary and framing are **built** (`src/message.h`,
`src/mesh.h`). Accept → mint → `adopt_session` → worker adoption → close is
**planned (stage B, 2026-09-03)**. The product protocol steps
(`S_WELCOME`, `C_SELECT_ROOM`, `S_ENTER_WORLD_OK`, `C_CHAT`, `S_CHAT`) are
**later**.

Status 2026-10-15: deferred by stage B § 1; the first io_uring data path speaks the study protocol of server-epoll. Not started.

The clean long-term design lets the acceptor own a pre-world
`SelectingWorld` state before worker adoption. **v1 does NOT do that** — it does
not add pre-world recv/framing to the acceptor, because that forces
acceptor-side session buffers and protocol parsing too early. v1 flow:

```
client connects
acceptor accepts fd
acceptor mints session_id + generation + fake account_id
acceptor posts adopt_session(fd, id, generation, account, initial_room) to worker 0
worker becomes SOLE fd owner; installs the session
worker sends S_WELCOME / S_ENTER_SELECTING
client sends C_SELECT_ROOM
worker joins room; sends S_ENTER_WORLD_OK
client sends C_CHAT   -> worker broadcasts S_CHAT to room members
client leaves/disconnects
worker posts session_closed to the acceptor
acceptor removes the mapping
```

`initial_room` is `k_no_room` on this immediate-adopt path; room selection
happens worker-side (`src/message.h:35-45`).

Mesh vocabulary is `src/message.h`; transport is `sds::pipe<N>` (a bounded
byte stream, no message boundaries — the same mechanism as `sds::ring_buffer`,
named for its mesh role). Framing lives in `src/mesh.h`: `mesh_post` publishes
`[header|body]` atomically via `pipe::enqueue2`, and the reader runs the SAME
length-prefix parse loop the socket path uses.

## 8. Worker packet loop

**Status: planned (stage B, 2026-09-03).** Not built. Today's
`worker_engine::run_loop()` bumps a heartbeat and yields until stopped
(`src/worker_engine.cpp:43-47`). Stage B § 3 and § 5 fix the receive, send
and tick shape this loop takes.

Completion-driven, not scan-every-session-every-tick:

```
while running:
  drain acceptor -> worker pipe (adopt / stop)
  submit pending io_uring work
  drain CQEs:
    recv completion -> commit bytes to that session's recv ring
                    -> parse ALL complete frames -> execute handlers in-thread
    send completion -> advance send state -> submit remainder if any
  run room/world tick placeholder
  heartbeat++
```

The CQE identifies the session; parse only that session's newly-arrived frames.
If a ready-queue is ever needed, push session ids onto it only when a CQE or
mesh event makes them ready — do not poll idle sessions.

## 9. Blocking event-loop wakeup caveat

**Status: planned (stage B, 2026-09-03).** Decided: stage B § 3.

The current skeleton loops call `lnx::this_thread::yield()` and nothing else
(`src/worker_engine.cpp:43-47`, `src/acceptor_engine.cpp:43-47`). There is no
io_uring call in `server-uring/src`. A cooperative stop flag is therefore
observed on the next iteration. **Once a loop blocks** in
`io_uring_wait_cqe`/`submit_and_wait`, an atomic stop flag alone is
insufficient: if no completion arrives, the thread sleeps in the kernel and
never observes the request.

The decision, from stage B § 3 and § 4:

- The worker waits in `io_uring_wait_cqe_timeout`, bounded by the tick
  deadline. A stop is observed within one tick.
- The acceptor writes an eventfd after each `adopt_session` post, and the
  worker keeps a read SQE on it, so an adoption wakes the worker without
  waiting for the tick.
- The acceptor calls `accept4` behind a 100 ms `poll()` on the listen socket,
  so its stop is observed without an eventfd on that side.

The stop flag is `thread_ctl::request_stop()` ([`thread_ctl.md`](thread_ctl.md)).
The thread wrapper underneath is
[`../../engine-uring/doc/runtime/thread.md`](../../engine-uring/doc/runtime/thread.md).

## 10. Future DB / auth model

**Status: later.**

```
acceptor -> db thread : AuthQuery (short-lived single-use ticket)
db thread -> Postgres over a Unix socket
db thread -> acceptor : AuthResult (validates session_id + generation)
acceptor  -> worker   : adopt_session
```

Ticket validation consumes the ticket transactionally; never block a worker
or the acceptor on a DB call.

## 11. Future logger model

**Status: later.**

One SPSC queue **per producer** (`Worker[i]`, `Acceptor`, `Supervisor`, later
the db thread). Producer timestamp = event time; logger timestamp = write time;
their difference measures logging backlog. A full logger queue must never block
a worker.

## 12. Non-goals for the current pass

**Status: planned (stage B, 2026-09-03)** for the first measured data path.

Status 2026-10-15: deferred by stage B § 1; the first io_uring data path speaks the study protocol of server-epoll. Not started.

Real login/auth, PostgreSQL, DDoS/session-interruption hardening, TLS,
persistence, multi-worker rooms, world migration, open-world partitioning,
final RTS/MMO game logic, and a Windows-native IOCP client are all out of
scope. **Prove the three-thread ownership model and room chat first.**
Benchmark claims about this server wait for its data path; the hypothesis
they will test, and the tick-budget experiment that tests it, are already
written in
[`../../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md`](../../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md).
The io_uring echo smoke
([`../../engine-uring/tests/net/echo_smoke_test.cpp`](../../engine-uring/tests/net/echo_smoke_test.cpp))
remains a low-level transport test, not the product milestone.
