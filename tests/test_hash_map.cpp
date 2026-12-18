// HashMap/HashSet: collision handling, wraparound, backward-shift erase,
// full table, and randomized comparison against std::unordered_map.
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "surgeq/ds/hash_map.hpp"
#include "surgeq/rng.hpp"
#include "test_support.hpp"

using surgeq::Status;
using surgeq::ds::HashMap;
using surgeq::ds::HashSet;

namespace {
// Terrible hash on purpose: everything collides into a few buckets, and
// keys >= 7 wrap around the end of an 8-bucket table.
struct BadTraits {
    static std::uint64_t hash(const std::uint64_t& k) { return k % 3 + 6; }
    static bool equal(const std::uint64_t& a, const std::uint64_t& b) { return a == b; }
};
// Composite key like the coalescing key (class, user key).
struct CoalesceKey {
    std::uint32_t cls;
    std::uint64_t key;
};
struct CoalesceTraits {
    static std::uint64_t hash(const CoalesceKey& k) { return surgeq::mix64(k.key ^ (std::uint64_t{k.cls} << 56)); }
    static bool equal(const CoalesceKey& a, const CoalesceKey& b) { return a.cls == b.cls && a.key == b.key; }
};
}  // namespace

TEST(init_rules) {
    HashMap<std::uint64_t, std::uint32_t>::Bucket b[8];
    HashMap<std::uint64_t, std::uint32_t> m;
    CHECK(m.init(b, 6) == Status::InvalidArgument);  // not power of two
    CHECK(m.init(b, 1) == Status::InvalidArgument);
    CHECK(m.init(nullptr, 8) == Status::InvalidArgument);
    CHECK(m.init(b, 8) == Status::Ok && m.max_size() == 6u);
}

TEST(basic_insert_find_erase) {
    std::vector<HashMap<std::uint64_t, std::uint32_t>::Bucket> b(16);
    HashMap<std::uint64_t, std::uint32_t> m;
    REQUIRE(m.init(b.data(), 16) == Status::Ok);
    CHECK(m.insert(5, 50) == Status::Ok);
    CHECK(m.insert(5, 51) == Status::AlreadyPresent && *m.find(5) == 50u);
    CHECK(m.assign(5, 52) == Status::Ok && *m.find(5) == 52u);
    std::uint32_t out = 0;
    CHECK(m.erase(5, &out) == Status::Ok && out == 52u);
    CHECK(m.erase(5, nullptr) == Status::NotPresent && m.find(5) == nullptr);
    CHECK(m.check_invariants());
}

TEST(full_table) {
    std::vector<HashSet<std::uint64_t>::Bucket> b(8);
    HashSet<std::uint64_t> s;
    REQUIRE(s.init(b.data(), 8) == Status::Ok);
    for (std::uint64_t k = 0; k < 6; ++k) CHECK(s.insert(k, 1) == Status::Ok);
    CHECK(s.insert(100, 1) == Status::Full);
    CHECK(s.insert(3, 1) == Status::AlreadyPresent);  // duplicate check before full check
    CHECK(s.contains(5) && !s.contains(100));
}

TEST(collisions_wrap_and_backward_shift) {
    std::vector<HashMap<std::uint64_t, std::uint32_t, BadTraits>::Bucket> b(8);
    HashMap<std::uint64_t, std::uint32_t, BadTraits> m;
    REQUIRE(m.init(b.data(), 8) == Status::Ok);
    // homes: k%3+6 -> 6,7,8&7=0 ; runs wrap past the end.
    for (std::uint64_t k : {0u, 3u, 1u, 6u, 2u, 4u}) CHECK(m.insert(k, static_cast<std::uint32_t>(k)) == Status::Ok);
    CHECK(m.check_invariants());
    for (std::uint64_t k : {0u, 1u, 3u}) {
        CHECK(m.erase(k, nullptr) == Status::Ok);
        CHECK(m.check_invariants());
    }
    for (std::uint64_t k : {6u, 2u, 4u}) CHECK(m.find(k) != nullptr && *m.find(k) == k);
    CHECK(m.insert(9, 9) == Status::Ok && m.check_invariants());
}

TEST(composite_keys_compare_in_full) {
    std::vector<HashMap<CoalesceKey, std::uint32_t, CoalesceTraits>::Bucket> b(16);
    HashMap<CoalesceKey, std::uint32_t, CoalesceTraits> m;
    REQUIRE(m.init(b.data(), 16) == Status::Ok);
    CHECK(m.insert({1, 42}, 7) == Status::Ok);
    CHECK(m.insert({2, 42}, 8) == Status::Ok);  // same user key, other class
    CHECK(*m.find({1, 42}) == 7u && *m.find({2, 42}) == 8u && m.find({3, 42}) == nullptr);
}

template <typename Traits>
static void randomized(std::uint32_t cap, std::uint64_t keyRange, std::uint64_t tag) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        std::vector<typename HashMap<std::uint64_t, std::uint64_t, Traits>::Bucket> b(cap);
        HashMap<std::uint64_t, std::uint64_t, Traits> m;
        REQUIRE(m.init(b.data(), cap) == Status::Ok);
        std::unordered_map<std::uint64_t, std::uint64_t> oracle;
        surgeq::Rng rng(seed, tag);
        for (std::uint32_t op = 0; op < 1000; ++op) {
            sqtest::set_context("cap=" + std::to_string(cap) + " seed=" + std::to_string(seed) + " op=" + std::to_string(op));
            const std::uint64_t k = rng.below(keyRange), v = rng.next_u64();
            const bool present = oracle.count(k) != 0;
            switch (rng.below(3)) {
                case 0: {
                    Status want = present ? Status::AlreadyPresent : (oracle.size() >= m.max_size() ? Status::Full : Status::Ok);
                    REQUIRE(m.insert(k, v) == want);
                    if (want == Status::Ok) oracle[k] = v;
                    break;
                }
                case 1: {
                    std::uint64_t out = 0;
                    REQUIRE(m.erase(k, &out) == (present ? Status::Ok : Status::NotPresent));
                    if (present) {
                        REQUIRE(out == oracle[k]);
                        oracle.erase(k);
                    }
                    break;
                }
                default: {
                    const std::uint64_t* got = m.find(k);
                    REQUIRE((got != nullptr) == present);
                    if (present) REQUIRE(*got == oracle[k]);
                }
            }
            REQUIRE(m.size() == oracle.size());
            REQUIRE(m.check_invariants());
        }
        for (const auto& kv : oracle) REQUIRE(m.find(kv.first) != nullptr && *m.find(kv.first) == kv.second);
    }
}

TEST(randomized_good_hash) { randomized<surgeq::ds::IntKeyTraits<std::uint64_t>>(64, 80, 0x4A54); }
TEST(randomized_bad_hash_heavy_collisions) { randomized<BadTraits>(32, 40, 0x4A55); }

TEST_MAIN()
