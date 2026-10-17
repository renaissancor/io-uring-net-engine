---
status: proposed
note: answers "what simulation does the tick run?" with a workload seam behind the tick hooks. Spin stays the cost-surface baseline; open-source and hand-written game parts (AOI, obstacle-heavy pathfinding, physics) plug in as proxy workloads that validate it. The seam lands in tick_logic.h, copied unchanged into both servers; the workloads come after stage B. Predictions P19–P21. 2026-05-19 Part 5.5 names pathfinding, AOI and AI/FSM as the expensive sub-steps, not physics. The kybernete path at :41 is unverified on this machine
---
# 2026-10-14 — Pluggable logic workloads: what the tick runs, and how a game plugs in

## 1. The question this answers

Every argument in
[`2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md`](2026-10-14-when-io-uring-is-justified-and-why-the-mesh-is-not.md)
rests on the logic term `T_logic`. The I/O term is measured against what is
left of the tick once logic has run. A real game's logic is heavy, branchy,
and irregular in memory. This repository has no game, and it is not going to
build one to answer an I/O question.

[`2026-09-02`](2026-09-02-where-io-uring-becomes-meaningful.md) § 7.2 and
§ 9 already chose to treat logic as **cost**. The knobs are:

- `LOGIC_NS_PER_ENTITY_TICK`, spun;
- `LOGIC_BYTES_PER_ENTITY`, the working set `W`.

The logic code is byte-identical on both servers. That stands, and it stays
the main instrument. The result is a surface over `L`, so a reader plugs in
their own game's `L`. Stage A's P1 has already shown that `W` does not
couple into the I/O term on this box.

What it leaves open is the reviewer's objection: **a spin loop is not
logic.** Real logic has branches, pointer chasing, spatial structures and
allocation. This note closes that gap without building content. It takes
the parts of a game tick that are heavy *and* standard, and runs them as
workloads behind one seam:

- AOI;
- pathfinding;
- physics.

These are the parts that
[`2026-05-19-server-architecture.md`](2026-05-19-server-architecture.md)
Part 5.5 names as the expensive sub-steps.

`~/code/kybernete` was considered as the workload and rejected. It is a
turn-based simulation with almost no user input, so it does not have the
shape of a tick driven by player input.

## 2. The seam

`tick_logic.h` already has the call sites:

- `session_add` / `session_remove`;
- `on_msg(fd)` on the handler path;
- `run_tick()` inside the timed tick phase.

The workload interface sits behind them. The loop hooks, the phase
histograms and the dump format do not change.

```cpp
struct workload {
    const char* name;
    void* (*create)(u32 max_entities, u64 seed);        // all allocation here
    void  (*add)(void* w, u32 entity);
    void  (*remove)(void* w, u32 entity);
    void  (*on_input)(void* w, u32 entity, u64 intent); // handler path: record only
    void  (*tick)(void* w, u32 dt_us);                  // the whole simulation step
};
```

- **Selected by `CHAT_LOGIC=spin|aoi|path|physics`.** The default is
  `spin`, which is the current behaviour unchanged. Every existing knob keeps
  its meaning under `spin`.
- **A plain table of function pointers, not a virtual interface.** It is one
  indirect call per hook per tick, and a library's C++ never leaks into the
  server's translation units.
- **It lives beside `tick_logic.h`**, the byte-identity rule of 2026-09-02
  § 7.2. Both servers carry identical copies; once workloads load libraries,
  they move to their own directory named for what it holds.
- **This is also the engine's plug point for a game.** A game that uses this
  engine supplies its own `workload`, in the same slot, called at the same
  moments. That fits the repository's stated purpose, "an engine a game
  server could use", and it is why several unlike workloads are worth having
  rather than one.

### 2.1 Inputs, and what stays off the wire

**The wire protocol does not change.** That is stage B's protocol-parity
decision, so `loadgen`, `fleet.py` and the verdict gates stay valid.

A chat frame becomes an intent by a fixed function of its bytes: a hash of
the payload selects a target cell or goal. Inputs are therefore
deterministic per run without any client change. Snapshot traffic stays the
chat tick frame (type 102). Workload state is not broadcast at this stage,
so the delivery term is the one already measured. Broadcasting entity state
would be a separate row, because it changes the bytes per tick.

## 3. The workloads

| name | built from | what it exercises | knobs |
|---|---|---|---|
| `spin` | existing burn plus block touch | pure cycles plus a dialled working set; the cost-surface baseline | `LOGIC_NS_PER_ENTITY_TICK`, `LOGIC_BYTES_PER_ENTITY` |
| `aoi` | hand-written uniform grid; each cell holds an entity list | spatial queries, irregular access; cost grows with density, O(F²) per crowded cell | grid size, query radius, entities per room |
| `path` | hand-written grid A* on a seeded obstacle map | branch-heavy search, unpredictable memory; per-tick cost is a distribution, not a constant | map size, obstacle density, re-paths per tick |
| `physics` | Jolt (or Box2D), one world step per tick | a library's own allocator and SIMD, a wide working set | body count, shapes |

**`path` first, with a hand-written A*.** It needs no dependency, it is fully
controllable, and it is the most logic-like of the four. Under it, entities
are given new goals by their intents and re-path.

Recast/Detour on a navmesh is the realistic version. It needs geometry and a
navmesh build first, so it is a later row and not the first.

**`physics` last.** It is the only workload that needs an external library at
all. Each external library comes in through CMake `FetchContent` at a pinned
tag:

- Jolt, MIT;
- Box2D, MIT;
- recastnavigation, zlib.

None of them goes under `~/vendor`; that is a reading shelf, not build
vendoring.

## 4. Rules a workload must obey

1. **Seeded and deterministic.** The same seed and the same input sequence
   give the same queries and the same cost. A path length that differs
   between runs makes two runs incomparable, so the obstacle map and the goal
   table derive from the seed.
2. **Allocation in `create`, not in `tick`, where the workload allows it.**
   A library that allocates per step, as a physics engine may, is measured
   as it is. It is reported, not hidden, because that is part of what real
   logic costs.
3. **Its cost is reported on the `L` axis.** Each run records the measured
   tick-phase µs per live entity per tick. The workload's row is then
   plotted on the same `L` axis as the spin surface. "Path at density 0.3"
   becomes "an `L` of 37 µs with this distribution", which is comparable.
4. **The tail is reported, not only the mean.** For `path` especially, the
   per-tick cost distribution (p50, p99, max) goes into the dump next to the
   phase histograms.
5. **No STL leaks into the server.** The server keeps its no-STL rule.
   Libraries use whatever they use internally, behind the function-pointer
   table, in their own translation units.

## 5. Predictions

- **P19 — spin is a valid proxy for the I/O question.** At a matched mean
  `L`, the I/O term per active connection per tick under `aoi` and `path` is
  within ±15 % of `spin`'s, under both epoll and io_uring. That is the run
  noise floor from the measurement rules. It extends P1's finding, that the
  working set does not couple into the I/O term, from a dialled block to
  real access patterns. If it fails, the spin surface misstates the I/O
  term, and the `N → N′` claim must be re-read on the workload rows.
- **P20 — the tail moves the overrun boundary before the mean does.** Under
  `path`, ticks overrun at a lower mean `L` than under `spin`, because a few
  expensive re-paths stack in one tick. The overrun count, not the mean,
  decides the capacity ceiling. This is 2026-09-02 § 6.1 ("tail, not mean")
  meeting real logic. It also means io_uring's returned budget is worth
  more under `path` than the mean arithmetic says.
- **P21 — a library allocator shows in the tick phase, not in I/O.** Under
  `physics`, tick-phase variance rises with the library's per-step
  allocation and the I/O term does not. If the I/O term rises too, the
  allocator and the socket path are contending for something such as the
  page allocator or the cache. That is a finding about co-locating logic
  and I/O on one core, the design's core premise.

## 6. Order

1. **During stage B, step 1.** When `tick_logic.h` is copied into server-uring, the
   `workload` table lands with `spin` as its only entry. Behaviour is
   identical, and the stage A/C numbers stay valid as the `spin` rows.
2. **After stage B's result note:** `path` (hand-written A*), then `aoi`.
   Each runs on both servers over the stage C grid, two passes, read
   against P19–P20.
3. **Later:** `physics` via Jolt, and Detour as the realistic `path`.

## 7. Rejected

- **`kybernete` as the workload.** It is turn-based with almost no user
  input, which is the wrong shape for a tick driven by player input.
- **Building game content to get "real" logic.** It is unrepeatable between
  runs, it is out of scope (2026-09-02 § 9), and the proxy workloads give
  real code shapes without it.
- **A virtual-interface plugin, or `dlopen`.** A function-pointer table is
  enough. Dynamic loading adds nothing to a measurement whose two sides must
  link the same bytes anyway.
- **Broadcasting workload state on the wire now.** It would change the
  delivery term and void the comparison with stage A/C. It is a later row
  of its own.
- **Detour before hand-written A*.** The navmesh build is a project of its
  own; the A* answers P19–P20 first.

## Rationale links

- [`2026-09-02-where-io-uring-becomes-meaningful.md`](2026-09-02-where-io-uring-becomes-meaningful.md)
  § 6.1 (tail, not mean), § 7.2 (synthetic tick, byte-identity), § 9 (no
  real content).
- [`2026-09-03-working-set-knob-for-the-tick-budget-experiment.md`](2026-09-03-working-set-knob-for-the-tick-budget-experiment.md)
  and [`../result-notes/2026-09-03-the-tick-budget-stage-a.md`](../result-notes/2026-09-03-the-tick-budget-stage-a.md)
  — P1, the working set does not couple into the I/O term. P19 extends it.
- [`2026-09-03-stage-b-the-io-uring-data-path.md`](2026-09-03-stage-b-the-io-uring-data-path.md)
  § 1 (protocol parity), § 5 (`tick_logic.h` copied unchanged), § 7 step 1,
  where the seam lands.
- [`2026-05-19-server-architecture.md`](2026-05-19-server-architecture.md)
  Part 5.5, the heavy sub-steps these workloads stand in for.
- `../server-epoll/tick_logic.h`, the hooks the seam sits behind.
