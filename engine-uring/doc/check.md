# check — fatal-check macro (`LNX_CHECK`)

> **Status:** landed
> **Source:** `src/check.h`
> **Namespace:** — (preprocessor macros)
> **Depends:** none

## Purpose

The project-wide fatal-assertion macro. No `<cassert>`, no `std::abort`, no
exceptions. On a failed condition it executes a software-breakpoint trap:
gdb-resumable in development, fatal in production (the kernel writes a core dump
if allowed). This matches Folly/abseil/Chromium `CHECK` semantics.

## API

```cpp
// Arch-aware software breakpoint (SIGTRAP where resumable, else fatal).
#define LNX_TRAP()      // int3 (x86) / brk (aarch64) / __builtin_debugtrap
                        // (clang) / __builtin_trap (fallback)

// Always-on fatal check — traps in BOTH debug and release. `cond` is always
// evaluated, so wrapping side-effecting calls is safe:
//     LNX_CHECK(pthread_mutex_lock(&m) == 0);
#define LNX_CHECK(cond)
```

There is **only** `LNX_CHECK`, always on. **No `LNX_DCHECK`** (debug-only
variant) exists in the codebase. Hot-path code that wants a debug-only check
uses `LNX_CHECK` instead; [`sync/mutex.md`](sync/mutex.md) is an example,
since its lock and unlock calls check the pthread return code unconditionally.
A debug-only tier, if ever wanted, would be added here first.

## Invariants

- On failure: `LNX_TRAP()` then `__builtin_unreachable()`. The unreachable hint
  lets the optimizer propagate the postcondition (`cond` holds) into later flow
  analysis, silencing `-Wnull-dereference` / `-Wuninitialized` on code that
  relies on the check for a non-null / initialized guarantee.
- Resuming past the trap in gdb is defined as "developer has explicitly broken
  the invariant". UB follow-on is consistent with the fatal-in-production half
  of the contract.

## Errors & edge cases

- `cond` false → trap (fatal). `cond` true → the `do{}while(0)` body is a no-op.
- The macro is a statement (`do { … } while (0)`), so it composes in `if`/`else`
  without brace surprises.

## Notes

- Trap instruction selection: clang → `__builtin_debugtrap()`; GCC x86 → `int3`;
  GCC aarch64 → `brk #0xf000`; anything else → `__builtin_trap()` (SIGILL, not
  resumable but always fatal).
- The no-`<cassert>`, no-`std::abort`, no-exceptions policy this macro serves
  is stated in [`04-coding-style.md`](04-coding-style.md) § "`std::` namespace
  policy".

## Test plan

No dedicated test. A death test of the trap needs a subprocess harness,
which the suite does not have. Every `LNX_CHECK` guard in the other units
compiles through this header, and the warning-clean build on the `default`
and `floor` presets is the only evidence that the unreachable hint does
its job.
