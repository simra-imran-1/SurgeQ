/* SurgeQ C ABI: the only surface the browser Worker (and other languages) use.
 *
 * Rules: extern "C", fixed-width integers only, 64-bit values split into
 * lo/hi 32-bit halves (JavaScript numbers cannot hold every 64-bit integer).
 * Every function returns a status code; 0 means OK.
 * Only <stdint.h> may be included here: this header is also read by C code.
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
    SQ_ERROR = 2
};

/* ABI version, so the Worker can refuse a mismatched .wasm. */
uint32_t sq_abi_version(void);

/* Engine version packed as major * 10000 + minor * 100 + patch. */
uint32_t sq_engine_version(void);

/* Toolchain proof. Writes the 64-bit hello hash as two 32-bit halves. */
int32_t sq_hello_hash(uint32_t seed_lo, uint32_t seed_hi, uint32_t n, uint32_t* out_lo, uint32_t* out_hi);

/* Same hash as 16 lowercase hex digits in a static buffer (not thread-safe).
 * Returns "" on invalid input. Convenient from JavaScript via UTF8ToString. */
const char* sq_hello_hash_hex(uint32_t seed_lo, uint32_t seed_hi, uint32_t n);

#ifdef __cplusplus
}
#endif

#endif /* SURGEQ_C_API_H */
