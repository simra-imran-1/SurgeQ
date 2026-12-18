// Deterministic, platform-independent random numbers.
//
// Everything here uses unsigned 64-bit arithmetic only, whose wrap-around is
// defined by the C++ standard, so g++ on Windows and Emscripten's clang produce
// identical bits. Never use std::rand, std::random_device, std::hash or
// floating point for anything that feeds a parity hash.
#ifndef SURGEQ_RNG_HPP
#define SURGEQ_RNG_HPP

#include <cstdint>

namespace surgeq {

// SplitMix64 finalizer (Steele, Lea, Flood 2014). A bijective 64-bit mixer.
constexpr std::uint64_t mix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Counter-based draw: the value depends only on (seed, tag, index), so a
// simulation can ask for "the estimate of job 17, attempt 2" in any order and
// get the same bits. Tags keep independent fields from sharing a stream.
constexpr std::uint64_t draw64(std::uint64_t seed, std::uint64_t tag, std::uint64_t index) {
    return mix64(seed ^ mix64(tag * 0xD1B54A32D192ED03ull + index));
}

// Sequential generator built on the same mixer, for code that just wants
// "the next number" (tests, the hello check, trace generation loops).
class Rng {
public:
    explicit constexpr Rng(std::uint64_t seed, std::uint64_t tag = 0) : seed_(seed), tag_(tag), counter_(0) {}

    std::uint64_t next_u64() { return draw64(seed_, tag_, counter_++); }

    std::uint32_t next_u32() { return static_cast<std::uint32_t>(next_u64() >> 32); }

    // Uniform integer in [0, bound) without modulo bias (rejection sampling).
    // bound == 0 returns 0.
    std::uint64_t below(std::uint64_t bound) {
        if (bound == 0) return 0;
        // Largest multiple of bound that fits: values >= limit are rejected.
        const std::uint64_t limit = (~std::uint64_t{0}) - ((~std::uint64_t{0}) % bound);
        for (;;) {
            const std::uint64_t v = next_u64();
            if (v < limit) return v % bound;
        }
    }

    std::uint64_t counter() const { return counter_; }

private:
    std::uint64_t seed_;
    std::uint64_t tag_;
    std::uint64_t counter_;
};

}  // namespace surgeq

#endif  // SURGEQ_RNG_HPP
