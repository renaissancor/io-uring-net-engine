# tick_logic — the tick-budget experiment's logic term and instrument

> **Status:** landed
> **Source:** `tick_logic.h` (header-only, every function `inline`)
> **Namespace:** `tick`
> **Depends:** nothing but libc and Linux (`mmap`, `clock_gettime`); no STL containers, no engine headers, by rule

## Purpose

A synthetic game tick for a chat server, and the instrument that times the
tick and the I/O around it. It exists so the epoll and io_uring servers can
be compared under the same logic load: the header is the logic term, held
byte-identical between the servers. The design is
[`../../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md`](../../design-notes/2026-09-02-where-io-uring-becomes-meaningful.md)
§ 7.2 as amended by
[`../../design-notes/2026-09-03-working-set-knob-for-the-tick-budget-experiment.md`](../../design-notes/2026-09-03-working-set-knob-for-the-tick-budget-experiment.md).

## API

### Knobs

Five, all from the environment, read once by `init()` (`tick_logic.h:218`).
With `CHAT_TICK_HZ` unset or 0, nothing else is read and every hook returns
before touching anything.

| knob | default | meaning |
|---|---|---|
| `CHAT_TICK_HZ` | 0 (off) | tick rate; period = 10^9 / hz ns |
| `LOGIC_NS_PER_ENTITY_TICK` | 0 | spun per live session per tick (`c_player`) |
| `LOGIC_NS_PER_MSG` | 0 | spun per inbound chat frame (`c_msg`) |
| `LOGIC_BYTES_PER_ENTITY` | 64 | W, each session's state block; a positive multiple of 64 |
| `CHAT_TICK_DUMP` | unset | path; raw phase histograms written here at shutdown |

`CHAT_TICK_MODE` is not one of them: it is read by `server.cpp`
([`server.md`](server.md)) and only requires that `init()` enabled the tick.

### Hooks

```cpp
namespace tick {
bool    init(size_t max_conns);        // read knobs, mmap the arena, calibrate; false = exit
void    session_add(int fd);           // on accept
void    session_remove(int fd);        // on close
void    on_msg(int fd);                // per inbound chat frame: touch the sender's block, spin c_msg

// The loop calls these in order each iteration:
int64_t timeout_ns();                  // before the wait; -1 = block, else ns to the deadline (>= 0)
void    drain_begin();                 // after the wait returns; counts one wake
void    drain_end();                   // after event processing
void    maybe_tick(void (*on_tick)() = nullptr);
                                       // after processing, before the flush; at the deadline:
                                       // run_tick(), then on_tick() inside the timed tick phase
void    flush_begin();                 // around the flush/reap tail
void    flush_end();

void    report();                      // at shutdown: [tick] summary to stdout, dump if configured
}
```

`server.cpp` passes `flush_tick_rooms` as `on_tick` under
`CHAT_TICK_MODE=coalesce`, so building stage C's tick frames is charged to
the tick phase; their `send()` calls land in the flush phase that follows.

### Output

Banner at `init()`:
`[cfg ] tick = <hz> Hz (period <ms> ms); logic <n> ns/entity/tick, <n> ns/msg, <W> B/entity (arena <slots> slots, <MB> MB); burn calibrated at <r> iters/ns`.

`report()` prints ticks, overruns and their percentage, handler calls,
sessions live at exit, then p50/p90/p99/p99.9/max in ms for `io drain`,
`tick` and `flush`, and p50/p90/p99/max wakes per period.

Dump format (`tick_logic.h:357`, `:119`), one file per run:

```
tick-dump v1 hz=<hz> ns_per_entity=<n> ns_per_msg=<n> bytes_per_entity=<W> iters_per_ns=<r>
ticks <n>
overruns <n>
msgs <n>
hist io_drain total=<n> overflow=<n> min=<ns> max=<ns> bucket_ns=1000
<bucket> <count>          one line per non-empty bucket
end
hist tick ...   end
hist flush ...  end
hist wakes ...  end       values are count x 1000, so a bucket index is a wake count
```

The `hist` block is the line format of `client-bench`'s histogram
(`client-bench/src/histogram.cpp:14`).

## Invariants

- **Byte identity.** Every server in the comparison includes this header
  unchanged. A few percent of drift in the logic term voids the comparison.
  Hence no STL, no engine headers, nothing a server could specialise.
- **Zero cost when off.** Every entry point tests `g.enabled` first; with no
  tick the loop is the one that produced the non-tick rows in
  `result-notes/`.
- **Per period** the instrument sums the time from each wake to the end of
  its event processing (drain), times the tick function, and sums the
  flush/reap tails, plus counts wakes. Each closed period adds one sample to
  each histogram. Buckets are 1 µs to 1 s; beyond is counted as overflow and
  a percentile inside it prints with a `+`.
- **Overrun rule.** A tick ending after `deadline + period` is an overrun;
  the next deadline is `now + period`, not caught up.
- **Spin, never sleep.** The cycle term burns a calibrated iteration count:
  one warm-up burn sized to about 20 ms, then the median of seven timed burns
  (`calibrate`, `:184`). No clock read inside the burn.
- **The memory term is a read-modify-write.** Each session owns a W-byte
  block in one `MAP_POPULATE`d arena indexed by fd; `touch_block` loads,
  folds and stores one word per 64 B line and stores the fold in the first
  line so it cannot be eliminated. The tick walks live blocks in slot order;
  `on_msg` touches the sender's block, the random-access half.
- Single-threaded: `g` and `t_mark` are plain globals.

## Errors & edge cases

| Condition | Behaviour |
|---|---|
| `LOGIC_BYTES_PER_ENTITY` not a positive multiple of 64 | `LOGIC_BYTES_PER_ENTITY must be a positive multiple of 64` on stderr; `init()` false; `server` exits 1 |
| arena, live bitmap or a histogram cannot be mapped | `perror("mmap arena")` for the arena; `init()` false; exit 1 |
| fd `< 0` or `>= slots` (slots = `max_conns + 64`) | `session_add`, `session_remove`, `on_msg` return without effect |
| a phase longer than 1 s | counted as overflow; percentiles inside it print `+` |
| `CHAT_TICK_DUMP` cannot be opened | `perror("CHAT_TICK_DUMP")`; the stdout report is already printed |
| a negative `CHAT_TICK_HZ` | parsed by `atoi` into a `uint32_t`, so it becomes a huge rate with period 0: a tick on every loop iteration. Not guarded |

## Known defects

- **`CHAT_TICK_HZ` is not range-checked** (above). A rate above 10^9 also
  gives period 0.
- **A session outside the arena is silently outside the experiment** (the
  fd-range row above). No counter records it.
- **No repo tool parses the dump.** `client-bench/tools/ticksweep.py`
  writes one per cell (`<tag>.tickdump`, `ticksweep.py:145`); stage B § 5
  says ticksweep "already parses" the format, which the code does not show.

## Notes

- **Planned copy, not done.** Stage B § 5
  ([`../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md))
  copies this header unchanged into `server-uring/src/`, so the io_uring
  worker calls the same hooks in the same order. The two copies must stay
  byte-identical: change both or neither. Status 2026-10-17: only
  `server.cpp` includes the header; `server_sds.cpp` does not
  ([`server_sds.md`](server_sds.md)). The pluggable-workload seam of
  [`../../design-notes/2026-10-14-pluggable-logic-workloads.md`](../../design-notes/2026-10-14-pluggable-logic-workloads.md)
  (`CHAT_LOGIC`) is also not built.
- The live-session set is a bitmap, so the tick walk costs one word test per
  64 slots and `__builtin_ctzll` per live session.
- The histograms are `mmap`ed, 4 MB each, resident only where touched.

## Test plan

No dedicated test. The header is exercised only through `server` runs:
stages A and C ([`../../result-notes/2026-09-03-the-tick-budget-stage-a.md`](../../result-notes/2026-09-03-the-tick-budget-stage-a.md),
[`../../result-notes/2026-09-03-the-tick-budget-stage-c.md`](../../result-notes/2026-09-03-the-tick-budget-stage-c.md)),
where the tick p50 tracked `N × L` within about 1 % (stage A § 2).
