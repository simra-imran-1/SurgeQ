# C ABI and frame layout (ABI version 2)

The browser Worker (`apps/web/src/engine/worker.ts`) talks to the engine only through `engine/include/surgeq/c_api.h`. TypeScript mirrors live in `apps/web/src/engine/abi.ts`. Change both together and bump `kAbiVersion` (`engine/include/surgeq/config.hpp`) and `ABI_VERSION` (`abi.ts`); the Worker refuses a mismatched `.wasm`.

## Conventions

- Integers only. 64-bit values travel as two `uint32` halves (lo, hi), little-endian.
- Functions return `SQ_OK` (0) or an error code; constructors return a handle `> 0` or a negative error code.
- Up to 16 scenarios and 8 runs exist at once. Every handle and length is checked.
- Validation errors are described by `sq_last_error_field/_index/_message` (e.g. `classes.serviceMaxMs`, index 1).

## Lifecycle

```text
s = sq_scenario_new(preset)                 0 dispatch, 1 checkout, 2 alert storm
sq_scenario_set(s, SQF_..., index, lo, hi)  any number of edits
sq_scenario_validate(s)                     optional; sq_run_new validates too
r = sq_run_new(s, policies*, laneCount)     1-4 lanes, one shared trace
sq_run_step_to(r, t_ms)                     all lanes, any number of times
sq_run_frame(r, lane, out*, capWords)       read state
sq_run_destroy(r); sq_scenario_destroy(s)
```

Seeking backwards = destroy and recreate the run, then step to the target (docs/DECISIONS.md D2).

## Frame (`sq_run_frame`), uint32 words

| Words | Content |
|---|---|
| 0 | magic `0x53514652` ("SQFR") |
| 1 | frame version (1) |
| 2-3 | now (ms, u64) |
| 4 | policy id |
| 5-8 | ready, pending, running, retry-wait |
| 9-11 | workers W, classes C, queue capacity |
| 12-14 | value delivered, deadline hits, utilization (parts per million) |
| 15-18 | p50, p95, p99 (ms, approximate), has-latency flag |
| 19-22 | on-time value (u64), eligible offered value (u64) |
| 23-27 | offered, max queue depth, evictions, promotions, attempts started |
| 28-40 | count per outcome (13, order of `sim::Outcome`) |
| 41-42 | total log records (u64) |
| 43 | series points available |
| 44 | finished flag |
| 45-47 | reserved |
| then W x 6 | worker: flags (bit0 busy, bit1 enabled, bit2 draining), job id, class, start ms, finish ms, 0 |
| then C x 8 | class: offered, on time, late, shed, expired, merged (dup+coalesced), other, in flight |
| then 1 + Q x 2 | queue sample (max 64) in serve order: job id, class |
| then 1 + H x 2 | heap X-ray (max 31) in array order: job id, class bits 0-7, urgent bit 8 |
| then 1 + L x 4 | last L (max 24) log records, oldest first: time, id, kind/outcome/attempt/worker bytes, class (0xFF = capacity event) |

## Series (`sq_run_series`), 8 words per point, one point per 100 ms

time, queue depth, pending, busy (low 16 bits) and enabled (high 16 bits) workers, on-time value (u64), eligible offered value (u64).

## Job (`sq_run_job`), 12 words

arrival, deadline, value, estimate, class, dedupe id, coalesce key, outcome, end time (`0xFFFFFFFF` while in flight), attempts, true service of attempt 1 (0 until it starts), attempt-1-failed flag.
