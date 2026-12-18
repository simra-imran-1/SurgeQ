// Log-bucket histogram for latencies (non-negative integers, e.g. ms).
//
// Buckets
//   Values 0..15 each get an exact bucket. Above that, every power-of-two
//   range [2^e, 2^(e+1)) is split into 8 equal sub-buckets, so a bucket's
//   width is at most 1/8 of its lower edge (relative error <= 12.5%).
//   Bucket of v >= 16:  e = floor(log2 v), sub = (v >> (e - 3)) & 7,
//                       index = 16 + (e - 4) * 8 + sub.
//   Covers the full uint64 range in 16 + 60 * 8 = 496 buckets.
//
// Percentiles
//   percentile(num, den) returns the UPPER edge of the bucket holding the
//   sample of rank ceil(count * num / den), clamped to the exact max seen.
//   So it is an approximate upper bound, labelled as such in the UI.
//
// Costs: add O(1); percentile O(buckets); merge O(buckets). Fixed 4 KB.
#ifndef SURGEQ_DS_LOG_HISTOGRAM_HPP
#define SURGEQ_DS_LOG_HISTOGRAM_HPP

#include <cstdint>

namespace surgeq {
namespace ds {

class LogHistogram {
public:
    static constexpr std::uint32_t kExact = 16;
    static constexpr std::uint32_t kSub = 8;
    static constexpr std::uint32_t kBuckets = kExact + (64 - 4) * kSub;  // 496

    LogHistogram() { clear(); }

    void clear() {
        for (std::uint32_t i = 0; i < kBuckets; ++i) counts_[i] = 0;
        count_ = 0;
        sum_ = 0;
        min_ = ~std::uint64_t{0};
        max_ = 0;
    }

    static std::uint32_t bucket_of(std::uint64_t v) {
        if (v < kExact) return static_cast<std::uint32_t>(v);
        const std::uint32_t e = 63u - static_cast<std::uint32_t>(__builtin_clzll(v));
        const std::uint32_t sub = static_cast<std::uint32_t>((v >> (e - 3u)) & 7u);
        return kExact + (e - 4u) * kSub + sub;
    }
    static std::uint64_t bucket_lower(std::uint32_t b) {
        if (b < kExact) return b;
        const std::uint32_t e = (b - kExact) / kSub + 4u, sub = (b - kExact) % kSub;
        return static_cast<std::uint64_t>(8u + sub) << (e - 3u);
    }
    static std::uint64_t bucket_upper(std::uint32_t b) {
        if (b < kExact) return b;
        const std::uint32_t e = (b - kExact) / kSub + 4u;
        return bucket_lower(b) + ((std::uint64_t{1} << (e - 3u)) - 1u);
    }

    void add(std::uint64_t v) {
        ++counts_[bucket_of(v)];
        ++count_;
        sum_ += v;  // wraps only after ~5e12 samples of 3.6e6 ms
        if (v < min_) min_ = v;
        if (v > max_) max_ = v;
    }

    void merge(const LogHistogram& o) {
        for (std::uint32_t i = 0; i < kBuckets; ++i) counts_[i] += o.counts_[i];
        count_ += o.count_;
        sum_ += o.sum_;
        if (o.count_ != 0) {
            if (o.min_ < min_) min_ = o.min_;
            if (o.max_ > max_) max_ = o.max_;
        }
    }

    std::uint64_t count() const { return count_; }
    std::uint64_t sum() const { return sum_; }
    std::uint64_t min() const { return count_ == 0 ? 0 : min_; }
    std::uint64_t max() const { return max_; }
    std::uint64_t bucket_count(std::uint32_t b) const { return b < kBuckets ? counts_[b] : 0; }

    // Approximate percentile, num/den in (0, 1]. Returns false when empty or
    // num/den is out of range. Integer-only, so identical on every platform.
    bool percentile(std::uint64_t num, std::uint64_t den, std::uint64_t* out) const {
        if (count_ == 0 || den == 0 || num == 0 || num > den) return false;
        // rank = ceil(count * num / den) without overflow for count < 2^32.
        const std::uint64_t rank = (count_ * num + den - 1u) / den;
        std::uint64_t seen = 0;
        for (std::uint32_t b = 0; b < kBuckets; ++b) {
            seen += counts_[b];
            if (seen >= rank) {
                const std::uint64_t up = bucket_upper(b);
                *out = up < max_ ? up : max_;
                return true;
            }
        }
        *out = max_;
        return true;
    }

    bool check_invariants() const {
        std::uint64_t total = 0;
        for (std::uint32_t i = 0; i < kBuckets; ++i) total += counts_[i];
        return total == count_ && (count_ == 0 || min_ <= max_);
    }

private:
    std::uint64_t counts_[kBuckets];
    std::uint64_t count_;
    std::uint64_t sum_;
    std::uint64_t min_;
    std::uint64_t max_;
};

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_LOG_HISTOGRAM_HPP
