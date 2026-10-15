---
status: proposed
note: restates the question of 2026-09-02 on the premise of 2026-05-19 Part 1 (single-thread content) and Part 5 (I/O folded into the owner), names the tension that premise creates with § 4 of the hypothesis, and answers why sockets go through io_uring while threads talk over a plain SPSC mesh. Adds the EVE proxy-tier counter-case (§ 4.1) and an edge-capacity track (§ 7.1, P16–P18). External claims checked 2026-10-14 and sourced at the end. Written before stage B exists; a discussion record, not a measurement. Known slips, 2026-10-15. The moby issue at :50 (46762) differs from the sources list (47532), unverified which is meant. A broadcaster role appears though server-uring/doc/10 § 3 has none. The 64 KiB per edge figure assumes uniform edges; the worker-to-acceptor edge is 16 KiB (server-uring/doc/mesh.md). § 4.1 and § 8 word the EVE case differently. § 5.4 was reordered 2026-10-15 as markdown only, no words changed
---
# 2026-10-14 — When io_uring is justified, and why the mesh between threads is not io_uring

A thinking session, not a build session. It started from "could this become a
paper" and ended up restating what the repository is measuring. Two things
came out. The first is the research question in the form the architecture
actually allows (§ 1–4). The second is the answer to a question a reader of
this engine will ask: **why does TCP go through io_uring while threads talk to
each other over a classical SPSC mesh?** (§ 5–6).

## 1. The premise is fixed, not under test

[`2026-05-19-server-architecture.md`](2026-05-19-server-architecture.md)
Part 1 still holds: the content logic of an interactive simulation is
single-threaded by necessity. The reasons are determinism, bounded tail
latency, atomicity of chained mutations, and reasoning cost. The server is
multi-threaded. The **owner of one room's state** is one thread, and Part 7's
table explains why a game zone cannot borrow a DBMS's concurrency.

Part 5 settled where the I/O goes. It is folded into that owner thread, and
[`doc/10`](../server-uring/doc/10-realtime-server-architecture.md) § 4
invariant 3 makes that non-negotiable. Splitting framing to another thread
was costed at 100–300 ns per packet and rejected. It only wins once parsing
exceeds ~500 ns per packet (crypto, decompression, JSON).

So "inline I/O versus I/O offloaded to another thread" is **not** a question
this repository asks again. This session briefly reopened it and then found
it already answered.

## 2. The question, restated

> On a thread whose serial budget is the scarce resource, how much of each
> tick does the I/O mechanism consume? And at what scale does replacing epoll
> with io_uring change a **discrete** outcome: a tick that overruns becoming
> one that fits, or the population at which the room must dilate time?

"Faster on average" is not the bar. io_uring costs complexity: buffer
lifetimes, completion ordering, short-send resubmission. It also carries an
operational risk, and both of these were checked on 2026-10-14:

- **Google restricts it.** Google's June 2023 security blog reported that 60 %
  of the kernel exploits submitted to its kCTF bounty targeted io_uring. It
  disabled io_uring on ChromeOS and on its production servers, and Android's
  seccomp filter keeps it unreachable from apps.
- **Docker blocks it by default.** The default seccomp profile blocks
  `io_uring_setup`, `io_uring_enter` and `io_uring_register` as a
  container-escape risk (moby#46762). A containerised deployment needs a
  custom profile to run this engine at all.

A few percent of mean CPU does not pay for that. A moved capacity ceiling
does.

The `poll`/`select` rung of
[`2026-09-02`](2026-09-02-where-io-uring-becomes-meaningful.md) § 8 stays
what it was: a study ladder. It is context below the control and never a
headline. The control for io_uring remains `server-epoll` with
`CHAT_FLUSH=batch CHAT_TICK_MODE=coalesce`.

## 3. The tension this premise creates

Two documents in this repository pull against each other, and the paper, if
there is one, lives in the gap between them:

- [`doc/10`](../server-uring/doc/10-realtime-server-architecture.md) § 2
  gives the decisive reason for io_uring as *realtime interaction latency and
  per-tick predictability*. That is a claim about the owner thread.
- [`2026-09-02`](2026-09-02-where-io-uring-becomes-meaningful.md) § 4–5
  predicts that at 300 players per thread, the normal zone, io_uring returns
  under 2 % of a 33 ms tick. Its two-tier verdict puts the benefit at the
  gateway and relay tier. That tier is the easiest one to scale out by adding
  threads, which weakens the justification exactly where the benefit is
  largest.

## 4. Where the tension resolves: the dense room

[`2026-05-19`](2026-05-19-server-architecture.md) Part 7 already names the
regime where both statements can be true: one shared context at 1,000 or more
players.

- **The room cannot be split.** Causally coherent mutation is serial.
- **Most players are active every tick**, so `N_a ≈ N`.
- **Logic already fills most of the period.**

Every microsecond the I/O layer gives back is then the margin between fitting
the tick and overrunning it. EVE's time dilation is the industry's name for
running out of that margin.

The claim to measure is therefore:

> io_uring raises the per-room capacity ceiling of Part 7 — `tick budget ÷
> per-player cost` — by moving the I/O term out of the denominator. Read as a
> population: the overrun (or time-dilation) onset moves from `N` to `N′`.

The stage A/C/B grid already has the axes for this. `N` runs to 10,000 and
`L` to 100 µs. The new reading is per `L`: the largest `N` with zero overruns
under each mechanism, and the ratio `N′/N`. Stage B's P8–P12 stand as
written. This adds a column to how they are read and changes no prediction.

### 4.1 The counter-case: EVE puts the sockets on a proxy tier

The industry's own dense-room example does not fold client I/O into the
owner. As CCP described it in 2008:

- **Proxy blades** take the player connections and relay them into the
  cluster.
- **SOL nodes** run the simulation. Each node's Python is single-threaded,
  and the busiest systems (Jita and others) get dedicated blades.

So the thread that dilates time does not own the client sockets. It sees a
few aggregated proxy connections, and `N_a` on that thread is the proxy
count, not the player count. The per-connection term that io_uring shrinks
mostly moves to the proxy, where adding processes scales it.

This is not the thread-level split Part 5 rejected. It is a process tier
that Part 6 already mentions for connection migration. It is still the
strongest objection to § 4's claim, and the write-up must answer it.

The answer to measure: inline io_uring on the owner competes with a proxy
tier. The proxy tier costs a hop of latency, a tier of machines, and
aggregated-frame handling on the owner. The `N → N′` reading has to be held
against what the owner would pay with the proxy tier in front of it.

## 5. Why sockets go through io_uring and the mesh does not

The two channels carry different traffic in different regimes. The same
reasoning that puts one on io_uring keeps the other off it.

| | socket I/O | inter-thread messages |
|---|---|---|
| path | **hot**: every active connection, every tick | **slow**: login handoff, close notify, later whisper, zone change, cross-room broadcast ([`2026-05-19`](2026-05-19-server-architecture.md) Part 8) |
| volume | `N_a` per tick, thousands | a handful per tick |
| budget | microseconds, on the owner thread | milliseconds (Part 8's table); UX absorbs it |
| what costs | the **kernel boundary**: 2–3 syscalls per active connection under epoll, measured ~3 µs per active connection per tick in stage C | nothing has to cross the kernel. A user-space queue is a store and a load |
| what io_uring removes | the per-op syscall, the thing that costs | there is no syscall to remove |

io_uring is a way to cross the kernel boundary cheaply. Socket bytes must
cross it, so the mechanism is chosen by how cheaply they cross. Messages
between two threads in one process never need to cross it. A single-producer
single-consumer pipe is an acquire-load and a release-store with no
read-modify-write ([`2026-05-19`](2026-05-19-server-architecture.md)
Part 4.5). It is the same protocol io_uring's own SQ and CQ rings use.
Routing those messages through the kernel would add the boundary io_uring
exists to amortise.

### 5.1 The io_uring-native alternative, and why it does not win here

`IORING_OP_MSG_RING` posts a CQE into another thread's ring. It is the
honest io_uring candidate for inter-thread messages, and its one real
advantage is the **wake**: the message and the wake-up arrive as one
completion in the loop the receiver already runs. Against it:

- **Sending needs a submit.** That is an `io_uring_enter` unless the sender
  batches it with socket SQEs or runs SQPOLL. A pipe push is a plain store.
- **The tick bounds the wait, so most messages need no wake.** The owner
  thread waits at most until the next tick deadline (stage B § 3,
  `io_uring_wait_cqe_timeout`). A slow-path message picked up at the next
  tick is at most one period late. That is 33 ms against Part 8's 1–100 ms
  budgets. Only messages that must not wait a tick need a wake, and adoption
  is the one such message today. Stage B gives it an eventfd for exactly
  that reason.

So the mesh is the default, with an eventfd wake on the few edges that need
it. MSG_RING is the measured alternative (§ 7), not the plan.

### 5.2 Why a mesh of SPSC edges rather than one MPSC inbox per thread

The reasons are design properties, not throughput:

- **No read-modify-write on any edge.** Each index has one writer. The
  never-block principle of Part 1.5 then holds by construction rather than by
  low contention.
  - A lock-based queue violates that principle outright, so it is a control
    and not a candidate.
  - A CAS-loop MPSC is lock-free but not wait-free.
  - A Vyukov-style MPSC makes the producer wait-free (one XCHG). A producer
    preempted between the exchange and the link stalls the consumer on that
    item, which moves the tail risk onto the owner thread.
- **Backpressure per edge.** A full edge names the producer that is behind.
  `mesh_post` returning false is drop-and-close on that edge, not a
  shared-queue stall.
- **Deterministic order by rule.** Each edge is FIFO. Across edges, the
  order is the consumer's drain order, a fixed rule the owner can replay.
  An MPSC inbox linearises arrivals by race, which is deterministic only if
  logged.
- **The graph is known at link time.** `roster.h` makes the edge set a
  compile-time constant.

### 5.3 The O(W²) edge count does not matter in this regime

A full mesh over `W` workers has `W(W−1)` edges. Today's mesh is a star:
`k_mesh_edge_count = 2 · k_worker_count` in `roster.h`, acceptor to each
worker and back. The quadratic case is the worry, and it is bounded by what a
worker is:

- **A worker is a pinned owner thread that is busy almost every cycle.** Two
  of them on SMT siblings share execution units and make each other's tick
  budget unpredictable. So `W` is bounded by **physical** cores. It is bounded
  further by what other threads take: acceptor, broadcaster, network softirq,
  and an SQPOLL kernel thread if one is ever enabled.
- **Realtime servers do not run 100-core single processes.** A large box runs
  several room or match processes, and each keeps a small `W`. Traffic
  between processes is not the mesh's problem.

| W | edges | memory at 64 KiB per edge | edges the owner scans per tick |
|---:|---:|---:|---:|
| 8 | 56 | 3.5 MB | 7 |
| 16 | 240 | 15 MB | 15 |
| 32 | 992 | 62 MB | 31 |

An empty edge is a check of the producer's index. While that cache line is
unchanged it is a local hit of a few ns. At `W = 16` the scan is on the order
of 100 ns per tick, about 0.0003 % of a 33 ms period.

The quadratic term is real and irrelevant at `W ≤` physical cores. That
sentence, with a measured number in it, is the whole performance argument the
mesh needs. Everything else in § 5.2 is design.

### 5.4 Room moves: the star is enough unless the world is seamless

§ 5's "slow path" holds for the mesh that exists today: a star from the
acceptor (SessionManager) to each worker. Whether it holds after that
depends on the kind of world.

**The default is a content contract: room moves happen only at boundaries
the content defines.** These are portals, gates, loading points, and
tunnels or lifts that hide a transition. The transition's presentation time
is the protocol's latency budget. Most "open world" games already work this
way:

- loading screens between zones (FF14, Lost Ark, Guild Wars 2);
- terrain or cutscenes that mask the server change;
- EVE's stargate jump, a session change dressed as a game mechanic, with a
  session-change timer written into the rules.

Truly seamless server meshing is rare and expensive. Star Citizen spent the
better part of a decade on it, and New World is recalled (not checked) as
another case. So the engine's contract is: **moves at boundaries, the
SessionManager protocol below, and nothing else.** The seamless case that
follows is an optional extension at research scale, recorded so that the
door is not closed by accident.

It is also **not the engine's to build**. Every hard decision in a seamless
grid is a content decision:

- what an entity is, and which of its state crosses a border;
- how wide a border is, which is the AOI radius;
- what a ghost must carry so the other side can see it;
- who resolves an interaction that spans a border, such as an attack from
  one cell into the next.

None of these can be fixed before the content layer exists. The engine
supplies the primitives: SPSC edges, the SessionManager's ownership
protocol, fd migration, POD transport and tick hooks. A game that wants a
seamless world composes its policy from them.

- **Instanced or zoned worlds** (MOBA or BR matches, dungeons, MMO zones
  behind a loading screen). A room move is a discrete world change with
  100 ms or more of UX budget. It goes through the SessionManager: the
  connection moves (fd migration) under the protocol below, and the SM
  alone decides and commits. Volume is small;
  10,000 moves per second is about 1 % of the SM thread. The star suffices,
  and § 5's table stands.

- **A seamless open world** (optional extension), divided into grid cells across workers. Here
  borders are crossed every few seconds, and fd migration on every crossing
  is neither cheap nor safe. Three ownerships separate:
  - **Connection** (fd, ring, buffers) moves rarely and lazily, with
    hysteresis, and always through the SM as the commit point.
  - **Entity authority** moves on the tick the entity crosses. The owning
    worker sends it directly to its neighbour over a grid edge as POD. The
    SM is not on this path: it would see positions a hop late and put a
    round trip on every crossing.
  - **Cell** is fixed to a worker. Contiguous regions per worker make most
    crossings worker-internal.

  While connection and entity are on different workers, that session's
  frames cross a grid edge as copies. That is the dedicated-I/O-thread shape,
  confined to sessions in transit. Ghost entities near a border are
  replicated every tick over the same edges. So in a seamless world the
  **grid edges are hot path** and § 7.1's P18 is the central measurement.

**The zone-move protocol for the instanced case.** The SessionManager is the
only authority over session ownership. Workers request ownership and the SM
grants it.

```
1. client → A : move request (TCP)
2. from here, any byte A receives for this session is a protocol
   violation → close. The client is told to stay silent until step 7,
   but that is not trusted
3. A : cancel the multishot recv; wait for BOTH the cancel CQE and the
       recv's final CQE (the one without IORING_CQE_F_MORE) — their order
       is not guaranteed
       wait for every in-flight send on the fd to complete
       all of step 3 under a deadline; exceeded (e.g. a client that stopped
       reading, so the send never completes) → close
   A → SM : release request + player state as POD
4. SM : decide feasibility itself; it holds the mapping, so it knows B's
        load. If refused → tell A, and A resumes the session
5. SM : commit the mapping A → B
   SM → B : take over the session + player state POD
6. B : install the session, arm the recv. A disconnect shows up here as a
       0-byte recv → B tells the SM, which resets the slot, zone
       membership included
7. B → client : move succeeded
```

Rules behind the steps:

- **One ring with operations in flight per fd at any time.** Who moves the
  bytes from socket to buffer does not matter; ownership is about which
  owner consumes them.
  - Receive side: if A still has a recv armed when B arms one, bytes from a
    client that broke rule 2 land on either ring.
  - Send side: if A's send is still waiting in the kernel when B sends, the
    bytes reach the client out of order.
- **Disconnect tracking and slot reset are the SM's job.**
- **Player state moves over the mesh through the SM**, not through the
  client and not through the DB.
- **No generation check is needed for stale owner messages here.**
  - Edges are FIFO, so A's messages sent before the release arrive before
    it.
  - A forgets the session once it releases it.
  - Every ownership message goes through the SM, so there is only one path.

  Generation still guards against session-slot reuse, as doc/10 has it. It
  matters again only once direct worker-to-worker grid edges create a second
  path.

Why this is the version to build:

- **The mapping has a single writer.** This is the SPSC principle applied to
  ownership itself.
- **There is a single path.**
- **The state machine is linear**, with only two branches: refusal and
  disconnect.
- **Every ambiguous case resolves to close.** That costs tens of
  milliseconds per move, which the content contract already pays for.

The bugs that remain sit in step 3, and the deadline and the `F_MORE` rule
are their guards.

Under the content contract the mesh is the **star** alone: connection
ownership, slow path, always present. The **grid** layer, carrying entity
authority and ghosts on the hot path, exists only if the seamless extension
is ever taken up. It would follow adjacency rather than all pairs, which
makes § 5.3's quadratic bound looser still.

### 5.5 What this shape buys and costs against the conventional server

The comparison is with gateway + IOCP/asio I/O pool + per-zone logic thread
fed by job queues. The assessment below was settled in discussion and has
not been measured.

**What it buys:**
- No per-packet copy, allocation or handoff.
- The kernel's copy lands in the cache of the core that handles the packet.
- No cores reserved for I/O.
- One fewer queueing point, so a better tail.
- One input order per owner, which makes replay possible.
- Local backpressure.
- Inter-thread traffic that scales with **boundary activity**, not total
  traffic: semantic POD batched per tick, not raw packets re-parsed on the
  far side.

**What it costs**, as the author weighed each:
- **Room-move complexity.** Real, but only in seamless worlds (§ 5.4).
- **Exposure to application-layer attack.** Real. Volumetric floods are an
  upstream problem for any design. SYN floods stop at the kernel and the
  acceptor, because a worker only sees adopted connections. What reaches
  the owner is an authenticated connection misbehaving. Bound it with:
  - auth before adoption;
  - a per-session token bucket at frame parse, with drop-and-close;
  - an XDP blocklist below the socket.
- **Heavy parsing on the owner.** The author's leading concern. Small-packet
  AES-GCM with AES-NI is roughly 0.1–0.5 µs, which is about 1 % of a
  10–100 µs per-player budget. That suggests Part 5's "1–3 µs per 1 KB" is
  high. kTLS moves TLS records into the kernel. Measure before calling it
  fatal.
- **The owner pays `io_uring_enter` and task_work.** Small: about
  0.2–0.4 µs per input over the conventional logic thread. There is a trap,
  though. Enters scale with wakes, not CQEs, and wakes ≈ `N_a` (P5, P10).
  `min_complete` or a coalescing wait is a stage B knob that trades latency
  for this cost.

**What does not count against it:**
- Fault isolation. A crashed worker kills the process in any single-process
  design, and it is a major incident either way.
- Restart. Patching means a process restart, and zoned games take
  maintenance windows.
- Platform. Simulation servers run on premises with a controlled kernel.

## 6. The ladder rhymes

The same three-step shape appears on both channels, which is worth saying
because it is how a reader will remember it:

| | socket I/O | inter-thread |
|---|---|---|
| scan everything, every time | `poll`: copy and wait-queue all `N` | SPSC mesh: check all `W−1` inbound edges |
| one ready list | `epoll`: O(ready) | one MPSC inbox: O(messages), producers contend |
| kernel posts completions | io_uring CQEs | `MSG_RING` CQEs |

On the socket side `N` is thousands and the scan is the C10K problem. On the
inter-thread side `W − 1` is under 32, so the scan is free and the simplest
rung wins. The scaling variable decides which rung is right, and here the
two variables differ by three orders of magnitude.

## 7. Predictions for the inter-thread comparison (a later track)

Not part of the main measurement, and not for the same write-up. One
question per paper.

- **P13.** At `W ∈ {2, 4, 8, 16}` and slow-path rates (≤ 100 messages per
  owner per tick), owner-thread time spent on inter-thread messaging is below
  0.1 % of a 33 ms tick for the SPSC mesh, a Vyukov MPSC inbox, and
  MSG_RING alike. Throughput does not decide the choice.
- **P14.** Under a burst, such as a broadcaster fanning out to every worker,
  owner-side p99.9 drain time is lowest for the SPSC mesh. The Vyukov inbox
  shows rare stalls on a preempted producer. A mutex queue shows
  contention-shaped tails and fails Part 1.5.
- **P15.** MSG_RING's per-message cost on the sender is dominated by the
  submit unless batched with socket SQEs. Its advantage appears only on edges
  that need a sub-tick wake.

### 7.1 What one edge can carry: bytes and latency

§ 5 describes today's traffic: a handful of slow-path messages per tick.
That is not the ceiling of what a realtime server sends between threads, and
the edge's capacity is worth knowing on its own. Several future paths carry
real volume:

- **Zone change**: a player's whole state serialised as POD (Part 6).
- **Border sync between adjacent rooms**: the "soft sharding" escape of
  Part 7. Per-tick entity state crosses the boundary every tick, so this is
  hot-path traffic over the mesh.
- **Cross-room broadcast**: one producer fanning out to every worker.
- **An aggregating proxy or relay**, if § 4.1 ever pushes the design that
  way. Every client frame then crosses a thread or process edge.

The question to measure is how many bytes per tick an edge can carry, and at
what latency, before it costs the owner thread a share of its budget that
matters.

There are two latencies, and only the second is the server's:

- **Edge latency.** Push to pop with the consumer spinning on the edge. This
  is the hardware number: a cache line moving between cores, tens to
  hundreds of ns. Same-CCX, cross-CCX, and cross-socket are separate rows.
  WSL2's synthetic topology cannot tell them apart, so that sweep belongs on
  a rented instance with a known layout.
- **Delivered latency.** Push until the owner acts on the message inside its
  loop. The owner drains once per loop pass, so this latency is set by the
  wait (bounded by the tick deadline), not by the edge. That is the § 5.1
  argument, measured instead of argued.

Both ends run on one machine, so one clock (TSC or `CLOCK_MONOTONIC`)
timestamps both. There is no clock-sync error to budget for, unlike the
socket bench.

The sweep:

- message size ∈ {64 B, 1 KiB, 16 KiB}
- offered rate up to edge saturation
- `W` producers into one owner
- owner either spinning, or running a tick with `L` µs of logic

Read for each cell:

- **bytes/s per edge**, at the point where `mesh_post` starts returning
  false (backpressure);
- **owner-thread ns per drained byte**;
- **delivered-latency p50 / p99 / p99.9**.

The client-bench lesson carries over directly. The producer side must be
shown not to be the bottleneck, or the edge's number is the producer's.

- **P16.** Edge latency is under 200 ns same-CCX and under 1 µs
  cross-socket. Edge bandwidth is bounded by `memcpy` and cache-line
  transfer, multiple GB/s per edge at 16 KiB messages, far above any
  per-tick volume above.
- **P17.** With the owner running a tick, delivered latency tracks the loop
  period, not the edge: p50 near half a loop pass, p99 at most one tick. The
  mesh is never the latency term. The loop shape is.
- **P18.** Border sync at 10,000 entities × 64 B per tick (about 640 KB per
  tick, ~19 MB/s at 30 Hz) costs the owner under 1 % of the period. If it
  costs more, the per-byte drain (parse and copy into owned state), not the
  edge, is the term to optimise.

## 8. Toward a write-up

Recorded so the next burst does not re-derive it.

- **Closest prior work found**: Jasny et al., *High-Performance DBMSs with
  io_uring: When and How to Use It*, PVLDB 19 (VLDB '26), arXiv 2512.04859.
  It asks the same "when" question for storage and shuffle and concludes
  that naive substitution gains little. One search found no io_uring-versus-
  epoll study of tick-based simulation servers. That gap is the claim's
  place.
- **Spine**: § 2–4. These are the per-tick I/O budget on a single owner
  thread and the capacity-ceiling shift `N → N′` in the dense room, measured
  by predict-then-measure, with falsified predictions (P1, P6) reported.
- **What is not a contribution**: `poll` versus `epoll` (C10K, 1999), and
  batching saving syscalls.
- **Gaps a reviewer will hit, in order**:
  1. Stage B is not built, so there is only half a comparison.
  2. WSL2 loopback only. A real-NIC pass on rented instances answers this,
     varying fleet size so the client is shown not to be the bottleneck.
     ENA PPS and bandwidth allowance counters must gate the verdict there.
  3. Synthetic logic. The § 9 rejection of 2026-09-02 is the answer.
  4. The industry precedents in 2026-05-19 Part 1 and Part 5 (WoW, EVE,
     Riot, Roblox, Source 2) are unsourced. EVE is now sourced, and it
     contradicts Part 5's "I/O folded in": client sockets terminate on a
     proxy tier (§ 4.1). Source the rest or drop them.
- **Order**: the write-up is a by-product of stage B, not a parallel project.
  A short Korean venue (KIISE KCC or KSC) first; a workshop only after the
  real-NIC pass.

## 9. Rejected

- **Re-litigating inline versus offloaded I/O.** Part 5 costed it, and doc/10
  § 4 made it an invariant.
- **Inter-thread messaging through io_uring by default.** § 5: there is no
  kernel boundary to amortise, and the tick bounds the latency that a wake
  would buy.
- **Folding the inter-thread comparison into the io_uring write-up.** Two
  questions in one paper blur both. § 7 is its own track.
- **A seamless grid as the default world model.** § 5.4: content-defined
  boundaries absorb the move latency, as most shipped games do. The grid is an
  optional extension.
- **Treating `W(W−1)` as a scaling problem.** § 5.3: `W` is bounded by
  physical cores, minus service threads, per process.

## Rationale links

- [`2026-05-19-server-architecture.md`](2026-05-19-server-architecture.md):
  Part 1 and 1.5 for the premise and never-block, Part 4.5 for SPSC without
  RMW, Part 5 for the inline-versus-split costing, Part 7 for the capacity
  ceiling and the dense-room regime, Part 8 for the slow-path budgets.
- [`2026-09-02-where-io-uring-becomes-meaningful.md`](2026-09-02-where-io-uring-becomes-meaningful.md):
  the cost model and the two-tier verdict that § 3 holds against doc/10.
- [`2026-09-03-stage-b-the-io-uring-data-path.md`](2026-09-03-stage-b-the-io-uring-data-path.md):
  the bounded wait and the eventfd adoption wake that § 5.1 leans on.
- [`../result-notes/2026-09-03-the-tick-budget-stage-c.md`](../result-notes/2026-09-03-the-tick-budget-stage-c.md):
  the ~3 µs per active connection per tick that the socket column of § 5
  quotes.
- [`../server-uring/doc/10-realtime-server-architecture.md`](../server-uring/doc/10-realtime-server-architecture.md):
  § 2 for io_uring's stated reason, § 4 for the ownership invariants.
- `../server-uring/src/roster.h`, `../server-uring/src/mesh.h`: today's
  star-shaped edge set and the framing over `sds::pipe`.
- External sources, checked 2026-10-14:
  - [Google Security Blog via Phoronix, June 2023](https://www.phoronix.com/news/Google-Restricting-IO_uring):
    the kCTF figure and the ChromeOS, Android and production restrictions.
  - [Docker seccomp documentation](https://docs.docker.com/engine/security/seccomp/)
    and [moby#47532](https://github.com/moby/moby/issues/47532): io_uring
    syscalls blocked by the default profile.
  - [CCP, "My node was equipped with the following..." (2008)](https://www.eveonline.com/news/view/my-node-was-equipped-with-the-following...)
    and [High Scalability, "EVE Online Architecture"](https://highscalability.com/eve-online-architecture/):
    the proxy and SOL tiers, and single-threaded nodes. Both are old
    sources; the current cluster may differ.
  - [Jasny et al., arXiv 2512.04859](https://arxiv.org/abs/2512.04859).
