#include "surgeq/c_api.h"

#include "surgeq/config.hpp"
#include "surgeq/hash.hpp"
#include "surgeq/hello.hpp"

namespace {

std::uint64_t join64(std::uint32_t lo, std::uint32_t hi) {
    return (static_cast<std::uint64_t>(hi) << 32) | static_cast<std::uint64_t>(lo);
}

char gHexBuffer[17];

}  // namespace

extern "C" {

uint32_t sq_abi_version(void) { return surgeq::kAbiVersion; }

uint32_t sq_engine_version(void) {
    return surgeq::kEngineVersionMajor * 10000u + surgeq::kEngineVersionMinor * 100u + surgeq::kEngineVersionPatch;
}

int32_t sq_hello_hash(uint32_t seed_lo, uint32_t seed_hi, uint32_t n, uint32_t* out_lo, uint32_t* out_hi) {
    if (out_lo == nullptr || out_hi == nullptr) return SQ_INVALID_ARGUMENT;
    std::uint64_t h = 0;
    if (surgeq::hello_hash(join64(seed_lo, seed_hi), n, &h) != surgeq::Status::Ok) return SQ_INVALID_ARGUMENT;
    *out_lo = static_cast<uint32_t>(h & 0xFFFFFFFFu);
    *out_hi = static_cast<uint32_t>(h >> 32);
    return SQ_OK;
}

const char* sq_hello_hash_hex(uint32_t seed_lo, uint32_t seed_hi, uint32_t n) {
    std::uint64_t h = 0;
    if (surgeq::hello_hash(join64(seed_lo, seed_hi), n, &h) != surgeq::Status::Ok) {
        gHexBuffer[0] = '\0';
        return gHexBuffer;
    }
    surgeq::to_hex16(h, gHexBuffer);
    return gHexBuffer;
}

}  // extern "C"
