// P0/P1 toolchain proof: a deterministic workload whose 64-bit hash must be
// identical in the native g++ build and the Emscripten (WASM) build.
#ifndef SURGEQ_HELLO_HPP
#define SURGEQ_HELLO_HPP

#include <cstdint>

#include "surgeq/status.hpp"

namespace surgeq {

// Largest n accepted by hello_hash (static buffers, no allocation).
constexpr std::uint32_t kHelloMaxOps = 65536;

// Runs `n` seeded operations through the indexed heap and the ring buffer and
// folds every observable result into one FNV-1a hash.
// Returns InvalidArgument if n == 0 or n > kHelloMaxOps.
Status hello_hash(std::uint64_t seed, std::uint32_t n, std::uint64_t* outHash);

}  // namespace surgeq

#endif  // SURGEQ_HELLO_HPP
