/* SurgeQ C ABI: the only surface the browser Worker (and other languages) use.
 *
 * Rules: extern "C", fixed-width integers only, 64-bit values split into
 * lo/hi 32-bit halves (JavaScript numbers cannot hold every 64-bit integer).
 * Functions return a status (0 = OK) or a handle (> 0) / negative status.
 * Only <stdint.h> may be included here: this header is also read by C code.
 * The frame layout is documented in docs/ABI.md and mirrored in
 * apps/web/src/engine/abi.ts. Bump SQ_ABI_VERSION when either changes.
 */
#ifndef SURGEQ_C_API_H
#define SURGEQ_C_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SQ_OK = 0,
    SQ_INVALID_ARGUMENT = 1,
    SQ_ERROR = 2,
    SQ_INVALID_CONFIG = 3,
    SQ_BUFFER_TOO_SMALL = 4,
    SQ_CAPACITY_EXCEEDED = 5,
    SQ_BAD_HANDLE = 6
};

/* ---- versions ---------------------------------------------------------- */
uint32_t sq_abi_version(void);
/* Engine version packed as major * 10000 + minor * 100 + patch. */
uint32_t sq_engine_version(void);

/* ---- toolchain proof --------------------------------------------------- */
int32_t sq_hello_hash(uint32_t seed_lo, uint32_t seed_hi, uint32_t n, uint32_t* out_lo, uint32_t* out_hi);
const char* sq_hello_hash_hex(uint32_t seed_lo, uint32_t seed_hi, uint32_t n);

/* ---- scenarios ---------------------------------------------------------- */
/* Field ids for sq_scenario_set / sq_scenario_get. `index` selects the class,
 * phase or capacity event; ignored for global fields. */
enum {
    SQF_SEED = 0, SQF_HORIZON_MS, SQF_WORKERS, SQF_QUEUE_CAPACITY, SQF_PENDING_CAPACITY,
    SQF_PENDING_MAX_WAIT_MS, SQF_DEDUPE_CAPACITY, SQF_CLASS_COUNT, SQF_PHASE_COUNT,
    SQF_CAPACITY_EVENT_COUNT, SQF_ALPHA, SQF_URGENCY_WINDOW_MS, SQF_FULL_MODE,
    SQF_PREDICTED_EXPIRY, SQF_SHEDDING, SQF_ADMISSION, SQF_INTERACTIVE, SQF_EXPIRE_PROTECTED,
    SQF_CLASS_FLAGS = 32, SQF_CLASS_VALUE, SQF_CLASS_DEADLINE_MS, SQF_CLASS_SERVICE_MIN_MS,
    SQF_CLASS_SERVICE_MAX_MS, SQF_CLASS_EST_ERROR_PCT, SQF_CLASS_RATE_MILLI, SQF_CLASS_PRIORITY,
    SQF_CLASS_FAILURE_PPM, SQF_CLASS_MAX_RETRIES, SQF_CLASS_COALESCE_KEYS, SQF_CLASS_DUPLICATE_PPM,
    SQF_CLASS_WAIT_TARGET_MS,
    SQF_PHASE_START_MS = 64, SQF_PHASE_END_MS, SQF_PHASE_MULTIPLIER_PERMILLE,
    SQF_EVENT_AT_MS = 80, SQF_EVENT_WORKERS
};

/* Creates a scenario from a preset (0 dispatch, 1 checkout, 2 alert storm).
 * Returns a handle > 0, or a negative status. */
int32_t sq_scenario_new(uint32_t preset);
int32_t sq_scenario_destroy(int32_t scenario);
int32_t sq_scenario_set(int32_t scenario, uint32_t field, uint32_t index, uint32_t value_lo, uint32_t value_hi);
int32_t sq_scenario_get(int32_t scenario, uint32_t field, uint32_t index, uint32_t* out_lo, uint32_t* out_hi);
/* Class names (display only), UTF-8, at most 23 bytes. */
int32_t sq_scenario_set_name(int32_t scenario, uint32_t cls, const char* utf8, uint32_t len);
const char* sq_scenario_get_name(int32_t scenario, uint32_t cls);
/* SQ_OK or SQ_INVALID_CONFIG; then sq_last_error_* describe the problem. */
int32_t sq_scenario_validate(int32_t scenario);
/* Expected arrivals over the horizon (approximate), low 32 bits. */
uint32_t sq_scenario_expected_arrivals(int32_t scenario);

const char* sq_last_error_field(void);
const char* sq_last_error_message(void);
int32_t sq_last_error_index(void);

/* ---- runs: one shared trace, up to 4 policy lanes ------------------------ */
/* policies: array of policy ids (0 FIFO, 1 Priority, 2 EDF, 3 Density, 4 SurgeQ). */
int32_t sq_run_new(int32_t scenario, const uint32_t* policies, uint32_t lane_count);
int32_t sq_run_destroy(int32_t run);
/* Advances every lane to target_ms (clamped to the horizon). */
int32_t sq_run_step_to(int32_t run, uint32_t target_ms);
uint32_t sq_run_now(int32_t run); /* virtual ms reached; 0 before the first step */
uint32_t sq_run_horizon(int32_t run);
uint32_t sq_run_trace_size(int32_t run);
int32_t sq_run_trace_hash(int32_t run, uint32_t* out_lo, uint32_t* out_hi);
int32_t sq_run_result_hash(int32_t run, uint32_t lane, uint32_t* out_lo, uint32_t* out_hi);

/* Writes one lane's frame as uint32 words (layout: docs/ABI.md). Returns the
 * number of words written, or a negative status. */
int32_t sq_run_frame(int32_t run, uint32_t lane, uint32_t* out, uint32_t capacity_words);
/* Chart series points from index `from` (8 words each). Returns points written. */
int32_t sq_run_series(int32_t run, uint32_t lane, uint32_t from, uint32_t* out, uint32_t max_points);
/* One job as seen by one lane (12 words). Returns words written. */
int32_t sq_run_job(int32_t run, uint32_t lane, uint32_t id, uint32_t* out, uint32_t capacity_words);

/* Memory helpers for JavaScript. */
void* sq_alloc(uint32_t bytes);
void sq_free(void* p);

#ifdef __cplusplus
}
#endif

#endif /* SURGEQ_C_API_H */
