// Ring buffer: edge cases plus randomized comparison against std::deque.
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "surgeq/ds/ring_buffer.hpp"
#include "surgeq/rng.hpp"
#include "test_support.hpp"

using surgeq::Status;
using surgeq::ds::RingBuffer;

TEST(init_rejects_bad_arguments) {
    RingBuffer<std::uint32_t> r;
    std::uint32_t buf[2];
    CHECK(r.init(nullptr, 2) == Status::InvalidArgument);
    CHECK(r.init(buf, 0) == Status::InvalidArgument);
    CHECK(r.init(buf, 2) == Status::Ok && r.empty() && r.check_invariants());
}

TEST(empty_and_full) {
    std::uint32_t buf[3];
    RingBuffer<std::uint32_t> r;
    REQUIRE(r.init(buf, 3) == Status::Ok);
    CHECK(r.front() == nullptr && r.back() == nullptr && r.at(0) == nullptr);
    CHECK(r.pop_front(nullptr) == Status::Empty && r.pop_back(nullptr) == Status::Empty);
    CHECK(r.push_back(1) == Status::Ok && r.push_back(2) == Status::Ok && r.push_back(3) == Status::Ok);
    CHECK(r.full() && r.push_back(4) == Status::Full && r.push_front(0) == Status::Full);
    CHECK(*r.front() == 1u && *r.back() == 3u && *r.at(1) == 2u && r.at(3) == nullptr);
}

TEST(capacity_one_cycles) {
    std::uint32_t buf[1];
    RingBuffer<std::uint32_t> r;
    REQUIRE(r.init(buf, 1) == Status::Ok);
    for (std::uint32_t i = 0; i < 10; ++i) {
        CHECK(r.push_back(i) == Status::Ok);
        CHECK(r.push_back(99) == Status::Full);
        std::uint32_t v = 0;
        CHECK(r.pop_front(&v) == Status::Ok && v == i);
        CHECK(r.push_front(i) == Status::Ok);
        CHECK(r.pop_back(&v) == Status::Ok && v == i);
        CHECK(r.empty() && r.check_invariants());
    }
}

TEST(wraparound_keeps_order) {
    std::uint32_t buf[5];
    RingBuffer<std::uint32_t> r;
    REQUIRE(r.init(buf, 5) == Status::Ok);
    std::uint32_t next = 0, expect = 0;
    for (int round = 0; round < 40; ++round) {  // head walks around many times
        while (!r.full()) CHECK(r.push_back(next++) == Status::Ok);
        std::uint32_t v = 0;
        for (int k = 0; k < 3; ++k) {
            CHECK(r.pop_front(&v) == Status::Ok && v == expect++);
        }
        CHECK(r.check_invariants());
    }
}

TEST(push_front_wraps_below_zero) {
    std::uint32_t buf[4];
    RingBuffer<std::uint32_t> r;
    REQUIRE(r.init(buf, 4) == Status::Ok);
    CHECK(r.push_front(1) == Status::Ok);  // head wraps to 3
    CHECK(r.push_front(0) == Status::Ok);
    CHECK(r.push_back(2) == Status::Ok);
    for (std::uint32_t i = 0; i < 3; ++i) CHECK(*r.at(i) == i);
    std::uint32_t v = 0;
    CHECK(r.pop_back(&v) == Status::Ok && v == 2u);
    CHECK(r.pop_back(&v) == Status::Ok && v == 1u);
    CHECK(r.pop_back(&v) == Status::Ok && v == 0u);
}

TEST(randomized_against_deque) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        surgeq::Rng rng(seed, 0x2146);
        const std::uint32_t cap = 1 + static_cast<std::uint32_t>(rng.below(17));
        std::vector<std::uint64_t> buf(cap);
        RingBuffer<std::uint64_t> r;
        REQUIRE(r.init(buf.data(), cap) == Status::Ok);
        std::deque<std::uint64_t> oracle;
        for (std::uint32_t op = 0; op < 1000; ++op) {
            sqtest::set_context("seed=" + std::to_string(seed) + " cap=" + std::to_string(cap) +
                                " op=" + std::to_string(op));
            const std::uint64_t v = rng.next_u64();
            std::uint64_t got = 0;
            switch (rng.below(5)) {
                case 0:
                    REQUIRE(r.push_back(v) == (oracle.size() == cap ? Status::Full : Status::Ok));
                    if (oracle.size() < cap) oracle.push_back(v);
                    break;
                case 1:
                    REQUIRE(r.push_front(v) == (oracle.size() == cap ? Status::Full : Status::Ok));
                    if (oracle.size() < cap) oracle.push_front(v);
                    break;
                case 2:
                    if (oracle.empty()) {
                        REQUIRE(r.pop_front(&got) == Status::Empty);
                    } else {
                        REQUIRE(r.pop_front(&got) == Status::Ok && got == oracle.front());
                        oracle.pop_front();
                    }
                    break;
                case 3:
                    if (oracle.empty()) {
                        REQUIRE(r.pop_back(&got) == Status::Empty);
                    } else {
                        REQUIRE(r.pop_back(&got) == Status::Ok && got == oracle.back());
                        oracle.pop_back();
                    }
                    break;
                default:
                    for (std::uint32_t i = 0; i < oracle.size(); ++i) REQUIRE(*r.at(i) == oracle[i]);
                    REQUIRE(r.at(static_cast<std::uint32_t>(oracle.size())) == nullptr);
            }
            REQUIRE(r.size() == oracle.size());
            REQUIRE(r.check_invariants());
        }
    }
}

TEST_MAIN()
