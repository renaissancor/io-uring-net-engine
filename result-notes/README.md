# Measured results

Numbers, and the conditions that make them mean anything. Kept apart from the
tools that produced them for one reason: **the tools change and the numbers
must not silently follow.** A result is only comparable to a later result if
the method that produced it is still written down beside it.

Until this repo existed, the epoll baseline lived in the load generator's
README, because `server-epoll` was then treated as disposable and anything
durable stored there died with it. That is no longer a constraint, and the
numbers now live where they belong.

## The control

The control for the io_uring server is `server-epoll` with `CHAT_FLUSH=batch
CHAT_TICK_HZ=30 CHAT_TICK_MODE=coalesce`, the stage C shape measured in
result-notes/2026-09-03-the-tick-budget-stage-c.md.

Its rows: [`2026-09-03-the-tick-budget-stage-c.md`](2026-09-03-the-tick-budget-stage-c.md),
read against their stage A twins in
[`2026-09-03-the-tick-budget-stage-a.md`](2026-09-03-the-tick-budget-stage-a.md).

The non-tick `batch` ladder is the chat-bench ceiling study: context, not the
control. That is the fleet baseline record of 2026-08-17 and the three
ceiling notes after it (2026-08-30, 2026-09-01, 2026-09-02). It answers where
the single-threaded epoll server stops, and how the instrument fooled itself
on the way. It cannot be the control, because the io_uring server will not run
that shape: stage B implements only `CHAT_TICK_MODE=coalesce`
([`../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md`](../design-notes/2026-09-03-stage-b-the-io-uring-data-path.md)
§ 5). Comparing against a shape without the tick would also credit io_uring
with batching the tick already provides (stage C § 4 item 2). The principle
the earlier record states still holds: a weak control group is not a control
group.

## Index

Every note, in date order. "Corrections" marks a note that carries a dated
`## Corrections (2026-10-15)` section at its end. A recorded number is
corrected there, beside the record, never over it.

| file | what it holds | corrections |
|---|---|---|
| [`2026-08-17-epoll-baseline-fleet.md`](2026-08-17-epoll-baseline-fleet.md) | Record, superseded as the control. The chat-bench epoll baseline: `immediate` against `batch`, three processes, rates 5 to 30. Its 2M knee is withdrawn. Also "One process cannot verify itself", the 86–93 % kernel share, and the caveats. Moved here from this file on 2026-10-15 | no |
| [`2026-08-17-interactive-client-defects.md`](2026-08-17-interactive-client-defects.md) | three defects a person found in `chatcli.py` in one minute, which no synthetic mode could reach: IME-split UTF-8 on stdin, the per-user payload cap, the traceback on every clean exit | yes |
| [`2026-08-17-three-instrument-defects.md`](2026-08-17-three-instrument-defects.md) | three instrument defects that kept printing plausible numbers: the strawman inline broadcast, the `[VOID]` ratio that flipped on noise, and receive-side coordinated omission. Home of the 136× finding (one process against three at 3M/s, after the stamp fix; 170× before it) | yes |
| [`2026-08-30-what-limits-the-server.md`](2026-08-30-what-limits-the-server.md) | what limits the server and why CPU% does not say. Findings that outlive any particular number, including the ones that turned out wrong | yes |
| [`2026-09-01-where-the-epoll-server-saturates.md`](2026-09-01-where-the-epoll-server-saturates.md) | the ceiling reached at last: 1.78 GB/s byte-bound, and what the server does past it (it sheds clients, and the instrument said `[ OK ]`) | yes |
| [`2026-09-02-stl-to-sds-the-measured-delta.md`](2026-09-02-stl-to-sds-the-measured-delta.md) | STL to `sds::` on both programs: the client's collapse was two `recv()` per socket, not its containers. The `sds::` control cuts server user-space at 8–10M and is lossless at the 1024 B rung where the STL server sheds | yes |
| [`2026-09-03-the-tick-budget-stage-a.md`](2026-09-03-the-tick-budget-stage-a.md) | **The current control's measurements, part 1: the rows stage C is read against.** The epoll server under a 30 Hz tick with immediate broadcast: I/O is ~16 µs per active connection per tick and nine tenths of it is the ten `send()` of the chat's fan-out. Coalescing cuts it 5×. The working-set knob does not couple into the I/O term (P1 falsified). The overrun boundary is `N × L ≈ period` | yes |
| [`2026-09-03-the-tick-budget-stage-c.md`](2026-09-03-the-tick-budget-stage-c.md) | **The current control's measurements, part 2: the control itself.** One send per player per tick, against stage A: I/O 16 → ~3 µs per active connection per tick, 3,000 players leave saturation (102 → 49 % CPU), wakes still ≈ N_a, fan-out gate intact. At 10k the tick's output burst is a new cost and the row gets worse, not better | yes |
| [`data/`](data/) | per-cell CSVs behind the tables, when a note has more rows than its text | no |

Method and instrument: [`../client-bench/`](../client-bench/). The verdict
rules that decide whether a run counts at all are in
[`../client-bench/README.md`](../client-bench/README.md) under "Verdicts and
exit codes". A run that voids is not a slow result. It is not a result.

## Where the baseline record went

Until 2026-10-15 this file also held an undated measurement record, the
fleet baseline of 2026-08-17. It now lives, verbatim, in
[`2026-08-17-epoll-baseline-fleet.md`](2026-08-17-epoll-baseline-fleet.md).
Older notes cite its sections as `README.md` § "Baseline: single-threaded
epoll server", § "One process cannot verify itself", § "Where the time goes"
and § "Caveats". All four are in that file, under the same headings.
