# Decisions record

This file records decisions that **override or clarify** `SurgeQ_Implementation_Plan.md`. Where the two disagree, this file wins. Settled 2026-12-18 after the plan review.

## D1. MVP tier

**Must ship:** P0 to P4 (toolchain, structures, simulator with 4 baselines, first 2-lane Arena, SurgeQ policy with admission, shedding, pending, coalescing, dedupe, retry, DLQ), a hosted **2-lane** Arena, the native CLI, and the video.

**Should (only after MVP is green):** snapshot time travel UI, CSV import, share URLs, 4 lanes, browser benchmarks tab, CMake install/export package, guided tour.

Stretch items stay as listed in the plan.

## D2. Replay is a deterministic re-run from t = 0

Scrubbing back re-runs the simulation from t = 0 to the target time. There are **no arena byte snapshots** in the MVP. Interactive runs are small (about 20k arrivals), so this should be fast. Checkpoints are added only if a P3 measurement shows a re-run takes more than about 100 ms.

Consequence for P1: structures don't need to be offset-addressed or snapshot-copyable. They still take caller-provided storage (no hidden allocation), which keeps memory use predictable.

## D3. Value-density fixed-point scale is 2^16

`rho = floor(value * 65536 / estService)` (was `* 1024`). Aging key `K = rho - alpha * arrival`, alpha in density units per ms, `0 <= alpha <= 100,000`.

Range check with the plan's caps (value <= 1,000,000, estService >= 1 ms, arrival <= 3,600,000 ms):
`rho <= 6.6e10`, `alpha * arrival <= 3.6e11`, so `|K| < 5e11`, far inside int64 (9.2e18).

Why: with 1024, a 1 s-old ping could outrank a fresh dispatch at the smallest nonzero alpha, leaving nothing between "no aging" and "aggressive". 2^16 gives 64x finer steps. Must be fixed before any golden hash depends on it.

## D4. Traffic generator v1 = Bernoulli microtrials

Per class, per 10 ms bucket, split the bucket into microtrials so each trial's probability is <= 0.05, compare an integer draw against a fixed-point threshold, enforce a hard per-scenario rate cap (configs above it are rejected with a clear error). **No Poisson CDF-table branch.** Generator version `1` is written into every trace header; any change to arrival bits bumps it.

## D5. Value denominator excludes duplicates and coalesced jobs

`Value delivered = on-time value / eligible offered value`, where *eligible offered value* excludes jobs that ended `DUPLICATE` or `COALESCED`. Those are reported as separate counts (and their value as separate totals). The conservation equation over **counts** still includes them, unchanged.

## D6. Interactive capacity

8,192 ready slots per policy, about 20,000 arrivals per interactive run. (The "queue up to 50,000" cap applies only to native CLI runs.)

## D7. Headline comparison

The video and F03 show **full SurgeQ vs FIFO and vs the best baseline** (EDF or value density, whichever scores higher on that scenario), never FIFO alone. Selection-only mode and ablations go in the docs as a table.

## D8. Week 1 is local-only

No hosting and no CI in week 1. CI arrives in P2, hosting in P3. P0's gate is: native g++ and WASM produce the **same hello hash**, with tests passing. (This also resolves the plan's line 56 contradiction: nothing is published before the course rules are checked.)

## D9. Toolchain pins

- Emscripten **7.0.5** (`emsdk install 7.0.5`). Don't use `latest`.
- C++17, CMake >= 3.21, Ninja.
- Native: MSYS2 UCRT64 g++ (record exact version in results).

## Pseudocode corrections (plan section "Pseudocode")

**P1. ON_FINISH retry goes to the ready-time heap, not a ready heap.** Retry-waiting jobs belong to no ready heap.

```text
if retry reservation available and t + delay <= deadline:
    state = RETRY_WAIT; reserve capacity
    retryTimeHeap.push(job, readyAt = t + delay)     // was: readyHeap.push(...)
```

When `readyAt` is reached (event phase 4), recheck actual expiry, release the reservation, then `addReady` (or terminal).

**P2. Expiry and promotion run once, in event phase 5, not again inside DISPATCH.** DISPATCH becomes:

```text
DISPATCH(t):                         // phase 6; phase 5 already expired/promoted at t
  while workerAvailableAt(t) and readyCount > 0:
      j = policy.select()            // SurgeQ: urgent EDF first, else max K
      removeReadyFromAllIndexes(j)
      ASSERT(t <= j.deadline)        // phase 5 guarantees this; a failure is a bug
      assign worker; state(j) = RUNNING
      schedule FINISH at t + trace.trueService(j.id, j.attempt)
  drainPendingIfCapacityReleased(t)  // may add ready work: loop phases 4-6 at t
                                     // until nothing changes (finite: no 0-ms service)
```

**P3. Protected arrivals and eviction (confirmed intended, with one clarification).** In full SurgeQ mode, when the pool is full, a protected arrival may evict the lowest-K **shed-eligible** resident regardless of K. Shed-eligible already excludes protected residents and (by default) urgent ones, so a protected job can never evict another protected job. If there is no eligible victim, the protected arrival goes to the bounded pending queue (or producer-rejected if that is full). In selection-only mode, protected arrivals never evict.

## Changing a golden value

A golden hash (`tests/fixtures/*golden*`) may only change in a commit that says *why* the output was meant to change (for example, the hello workload changed). Never update one just to make a failing parity test pass: a mismatch between native and WASM is a real bug.

## D10. Hash map deletes by backward shift, not tombstones

The plan's EMPTY/OCCUPIED/TOMBSTONE table is replaced by linear probing with **backward-shift deletion**: on erase, later entries of the same probe run move back into the hole. No tombstones means probe lengths never degrade and no rebuild step is needed. Load is capped at 3/4 and the table never grows during a run (size it for the worst case).

## D11. No arena allocator in the MVP

The arena allocator existed to make byte snapshots possible (D2 removed those). Structures take caller-provided arrays instead; a per-policy `State` struct owns fixed-size storage. Revisit only if checkpoints come back.

## D12. Predicted expiry may also drop protected jobs (default on)

The plan exempted protected jobs from predicted expiry. Experiments (docs/EXPERIMENTS.md) showed that under heavy overload, hopeless protected jobs then run late, earn nothing and block other protected work: SurgeQ fell 12 pp behind value density on checkout at x2.0. With `expireProtected = 1` (full mode only), a protected job whose estimate says it can no longer finish by its deadline is dropped as `expired (predicted)`, reported separately. Protected jobs are still never *shed for space*. Set it to 0 to restore the plan's original behaviour; the ablation table reports both.
