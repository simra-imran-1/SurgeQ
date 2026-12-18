// Pins the exact bits of the RNG and hash, so a change that would silently
// break every golden trace fails here first.
#include <cstdint>

#include "surgeq/hash.hpp"
#include "surgeq/rng.hpp"
#include "test_support.hpp"

TEST(splitmix_known_values) {
    // Reference SplitMix64 outputs for state 0: the first next() returns
    // mix64(0) = 0xE220A8397B1DCDAF.
    CHECK(surgeq::mix64(0) == 0xE220A8397B1DCDAFull);
}

TEST(fnv1a_known_values) {
    surgeq::Fnv1a64 h;
    CHECK(h.value() == 0xCBF29CE484222325ull);  // empty input
    h.add_byte('a');
    CHECK(h.value() == 0xAF63DC4C8601EC8Cull);  // FNV-1a 64 of "a"
}

TEST(rng_below_is_in_range_and_deterministic) {
    surgeq::Rng a(7, 1), b(7, 1);
    for (int i = 0; i < 10000; ++i) {
        const std::uint64_t bound = 1 + static_cast<std::uint64_t>(i % 97);
        const std::uint64_t x = a.below(bound);
        CHECK(x < bound);
        CHECK(x == b.below(bound));
    }
    CHECK(a.below(0) == 0u);
}

TEST(draw64_is_order_independent) {
    const std::uint64_t first = surgeq::draw64(42, 3, 1000);
    for (std::uint64_t i = 0; i < 1000; ++i) (void)surgeq::draw64(42, 3, i);
    CHECK(surgeq::draw64(42, 3, 1000) == first);
    CHECK(surgeq::draw64(42, 4, 1000) != first);  // different tag, different stream
}

TEST(hex16) {
    char buf[17];
    surgeq::to_hex16(0x0123456789ABCDEFull, buf);
    CHECK(std::string(buf) == "0123456789abcdef");
}

TEST_MAIN()
