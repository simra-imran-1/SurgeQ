// MonotonicMaxWindow vs a naive window scan; LogHistogram vs exact sorted
// samples.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "surgeq/ds/log_histogram.hpp"
#include "surgeq/ds/monotonic_window.hpp"
#include "surgeq/rng.hpp"
#include "test_support.hpp"

using surgeq::Status;
using surgeq::ds::LogHistogram;
using surgeq::ds::MonotonicMaxWindow;

TEST(window_basic) {
    MonotonicMaxWindow::Sample buf[8];
    MonotonicMaxWindow w;
    REQUIRE(w.init(buf, 8, 10) == Status::Ok);
    std::int64_t m = 0;
    CHECK(!w.max(&m));
    CHECK(w.add(0, 5) == Status::Ok && w.max(&m) && m == 5);
    CHECK(w.add(3, 2) == Status::Ok && w.max(&m) && m == 5);
    CHECK(w.add(3, 2) == Status::Ok && w.retained() == 2u);  // equal value, same time
    CHECK(w.add(10, 1) == Status::Ok && w.max(&m) && m == 2);  // t=0 expired (0 <= 10-10)
    CHECK(w.add(11, 4) == Status::Ok && w.max(&m) && m == 4);
    CHECK(w.add(5, 1) == Status::InvalidArgument);  // time went backwards
    w.expire(100);
    CHECK(w.empty() && w.check_invariants());
    CHECK(w.init(buf, 8, 0) == Status::InvalidArgument);
}

TEST(window_overflow_is_reported) {
    MonotonicMaxWindow::Sample buf[3];
    MonotonicMaxWindow w;
    REQUIRE(w.init(buf, 3, 1000) == Status::Ok);
    for (std::int64_t t = 0; t < 5; ++t) CHECK(w.add(t, 100 - t) == Status::Ok);  // strictly decreasing
    CHECK(w.overflowed() && w.retained() == 3u && w.check_invariants());
}

TEST(window_randomized_against_naive) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        surgeq::Rng rng(seed, 0xD3C);
        const std::int64_t window = 1 + static_cast<std::int64_t>(rng.below(50));
        std::vector<MonotonicMaxWindow::Sample> buf(1024);
        MonotonicMaxWindow w;
        REQUIRE(w.init(buf.data(), 1024, window) == Status::Ok);
        std::vector<std::pair<std::int64_t, std::int64_t>> all;
        std::int64_t t = 0;
        for (std::uint32_t op = 0; op < 1000; ++op) {
            sqtest::set_context("seed=" + std::to_string(seed) + " op=" + std::to_string(op));
            t += static_cast<std::int64_t>(rng.below(4));  // includes equal times
            const std::int64_t v = static_cast<std::int64_t>(rng.below(20));
            REQUIRE(w.add(t, v) == Status::Ok);
            all.push_back({t, v});
            std::int64_t naive = INT64_MIN;
            for (const auto& s : all) {
                if (s.first > t - window) naive = std::max(naive, s.second);
            }
            std::int64_t got = 0;
            REQUIRE(w.max(&got) && got == naive);
            REQUIRE(w.check_invariants());
        }
        REQUIRE(!w.overflowed());
    }
}

TEST(histogram_bucket_edges) {
    for (std::uint64_t v = 0; v < 16; ++v) CHECK(LogHistogram::bucket_of(v) == v);
    CHECK(LogHistogram::bucket_of(16) == 16u && LogHistogram::bucket_lower(16) == 16u && LogHistogram::bucket_upper(16) == 17u);
    CHECK(LogHistogram::bucket_of(31) == 23u && LogHistogram::bucket_upper(23) == 31u);
    CHECK(LogHistogram::bucket_of(32) == 24u && LogHistogram::bucket_lower(24) == 32u);
    CHECK(LogHistogram::bucket_of(~std::uint64_t{0}) == LogHistogram::kBuckets - 1u);
    CHECK(LogHistogram::bucket_upper(LogHistogram::kBuckets - 1u) == ~std::uint64_t{0});
    // Every bucket's range maps back to itself, and buckets tile the line.
    for (std::uint32_t b = 0; b < LogHistogram::kBuckets; ++b) {
        CHECK(LogHistogram::bucket_of(LogHistogram::bucket_lower(b)) == b);
        CHECK(LogHistogram::bucket_of(LogHistogram::bucket_upper(b)) == b);
        if (b + 1 < LogHistogram::kBuckets) CHECK(LogHistogram::bucket_upper(b) + 1 == LogHistogram::bucket_lower(b + 1));
    }
}

TEST(histogram_empty_and_args) {
    LogHistogram h;
    std::uint64_t out = 0;
    CHECK(!h.percentile(50, 100, &out) && h.count() == 0 && h.min() == 0);
    h.add(7);
    CHECK(!h.percentile(0, 100, &out) && !h.percentile(101, 100, &out) && !h.percentile(1, 0, &out));
    CHECK(h.percentile(100, 100, &out) && out == 7u);
}

TEST(histogram_percentiles_vs_exact) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        sqtest::set_context("seed=" + std::to_string(seed));
        surgeq::Rng rng(seed, 0x4157);
        LogHistogram h, half1, half2;
        std::vector<std::uint64_t> xs;
        for (int i = 0; i < 1000; ++i) {
            // Mix of small exact values and a long tail up to 3.6e6 ms.
            const std::uint64_t v = rng.below(4) == 0 ? rng.below(16) : rng.below(1u << (1 + rng.below(22)));
            h.add(v);
            (i % 2 ? half1 : half2).add(v);
            xs.push_back(v);
        }
        std::sort(xs.begin(), xs.end());
        REQUIRE(h.check_invariants() && h.count() == 1000u && h.min() == xs.front() && h.max() == xs.back());
        for (std::uint64_t p : {50u, 95u, 99u, 100u}) {
            std::uint64_t approx = 0;
            REQUIRE(h.percentile(p, 100, &approx));
            const std::uint64_t exact = xs[static_cast<std::size_t>((1000 * p + 99) / 100 - 1)];
            REQUIRE(approx >= exact);                 // upper edge
            REQUIRE(approx - exact <= exact / 8 + 1);  // within one bucket width
        }
        half1.merge(half2);
        for (std::uint32_t b = 0; b < LogHistogram::kBuckets; ++b) REQUIRE(half1.bucket_count(b) == h.bucket_count(b));
        REQUIRE(half1.sum() == h.sum() && half1.min() == h.min() && half1.max() == h.max());
    }
}

TEST_MAIN()
