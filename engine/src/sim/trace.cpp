#include "surgeq/sim/trace.hpp"

#include "surgeq/hash.hpp"
#include "surgeq/rng.hpp"

namespace surgeq {
namespace sim {

namespace {

// Field tags keep the random streams of different fields independent.
constexpr std::uint64_t kTagArrival = 0x41525256ull << 8;  // per class: | cls
constexpr std::uint64_t kTagOffset = 0x4F465354ull << 8;
constexpr std::uint64_t kTagEstimate = 0x45535431ull;
constexpr std::uint64_t kTagKey = 0x4B455931ull;
constexpr std::uint64_t kTagDup = 0x44555031ull;
constexpr std::uint64_t kTagDupPick = 0x44555032ull;
constexpr std::uint64_t kTagService = 0x53564331ull;
constexpr std::uint64_t kTagFail = 0x4641494Cull;
constexpr std::uint64_t kTagJitter = 0x4A495431ull;

constexpr std::int64_t kBucketMs = 10;
constexpr std::uint64_t kMaxTrialPpm = 50000;  // p <= 0.05 per micro-trial
constexpr std::uint32_t kRecentIds = 16;

// Uniform in [0, bound). Modulo bias is below bound / 2^64 (negligible for
// bound < 2^32) and, more importantly, identical on every platform.
std::uint64_t uniform(std::uint64_t seed, std::uint64_t tag, std::uint64_t index, std::uint64_t bound) {
    return bound == 0 ? 0 : draw64(seed, tag, index) % bound;
}

bool chance_ppm(std::uint64_t seed, std::uint64_t tag, std::uint64_t index, std::uint32_t ppm) {
    return uniform(seed, tag, index, 1000000u) < ppm;
}

std::uint32_t multiplier_at(const Scenario& s, std::int64_t t) {
    for (std::uint32_t i = 0; i < s.phaseCount; ++i) {
        if (t >= s.phases[i].startMs && t < s.phases[i].endMs) return s.phases[i].multiplierPermille;
    }
    return 1000;
}

struct BucketPlan {
    std::uint32_t trials;
    std::uint32_t threshold;  // success if (draw >> 32) < threshold
};

BucketPlan plan(std::uint32_t rateMilli, std::uint32_t multPermille) {
    // Expected arrivals per bucket, in millionths: rate/s x 10 ms x mult.
    const std::uint64_t eppm = static_cast<std::uint64_t>(rateMilli) * multPermille / 100u;
    if (eppm == 0) return BucketPlan{0, 0};
    const std::uint64_t m = (eppm + kMaxTrialPpm - 1) / kMaxTrialPpm;
    // threshold = (eppm / m) / 1e6 * 2^32
    const std::uint64_t thr = (eppm << 32) / (1000000u * m);
    return BucketPlan{static_cast<std::uint32_t>(m), static_cast<std::uint32_t>(thr)};
}

}  // namespace

Status Trace::generate(const Scenario& s, std::uint32_t maxArrivals) {
    seed_ = s.seed;
    for (std::uint32_t c = 0; c < kMaxClasses; ++c) classes_[c] = s.classes[c];
    const std::int64_t buckets = (s.horizonMs + kBucketMs - 1) / kBucketMs;

    // Two passes over the same draws: count, then fill. Avoids guessing a size.
    for (int pass = 0; pass < 2; ++pass) {
        std::uint32_t n = 0;
        std::uint32_t recent[kMaxClasses][kRecentIds];
        std::uint32_t recentCount[kMaxClasses] = {};
        std::uint32_t recentHead[kMaxClasses] = {};
        for (std::int64_t b = 0; b < buckets; ++b) {
            const std::int64_t bucketStart = b * kBucketMs;
            const std::uint32_t mult = multiplier_at(s, bucketStart);
            const std::uint32_t firstInBucket = n;
            for (std::uint32_t c = 0; c < s.classCount; ++c) {
                const BucketPlan p = plan(s.classes[c].ratePerSecMilli, mult);
                for (std::uint32_t k = 0; k < p.trials; ++k) {
                    const std::uint64_t idx = (static_cast<std::uint64_t>(b) << 24) | k;
                    if (static_cast<std::uint32_t>(draw64(s.seed, kTagArrival | c, idx) >> 32) >= p.threshold) continue;
                    const std::int64_t t = bucketStart + static_cast<std::int64_t>(uniform(s.seed, kTagOffset | c, idx, kBucketMs));
                    if (t >= s.horizonMs) continue;
                    if (n >= maxArrivals) return Status::Full;
                    if (pass == 1) {
                        Arrival& a = arrivals_[n];
                        a.time = t;
                        a.cls = static_cast<std::uint8_t>(c);
                        // Temporarily store (class, trial) order key in id for the sort below.
                        a.id = (c << 24) | k;
                    }
                    ++n;
                }
            }
            if (pass == 0) continue;
            // Insertion sort this bucket by (time, class, trial). Buckets are
            // tiny (a handful of arrivals), so this is effectively linear.
            for (std::uint32_t i = firstInBucket + 1; i < n; ++i) {
                const Arrival key = arrivals_[i];
                std::uint32_t j = i;
                while (j > firstInBucket &&
                       (arrivals_[j - 1].time > key.time || (arrivals_[j - 1].time == key.time && arrivals_[j - 1].id > key.id))) {
                    arrivals_[j] = arrivals_[j - 1];
                    --j;
                }
                arrivals_[j] = key;
            }
            // Fill the visible fields now that final ids (indices) are known.
            for (std::uint32_t i = firstInBucket; i < n; ++i) {
                Arrival& a = arrivals_[i];
                const JobClass& jc = s.classes[a.cls];
                a.id = i;
                a.deadline = a.time + jc.deadlineMs;
                a.value = jc.value;
                const std::uint32_t mean = (jc.serviceMinMs + jc.serviceMaxMs) / 2u;
                const std::uint32_t err = mean * jc.estErrorPct / 100u;
                std::uint32_t est = mean - err + static_cast<std::uint32_t>(uniform(s.seed, kTagEstimate, i, 2u * err + 1u));
                a.estMs = est < 1 ? 1 : est;
                a.coalesceKey = (jc.flags & kCoalescible) ? static_cast<std::uint32_t>(uniform(s.seed, kTagKey, i, jc.coalesceKeys)) : 0;
                a.dedupeId = i;
                const std::uint32_t c = a.cls;
                if (jc.duplicatePpm != 0 && recentCount[c] != 0 && chance_ppm(s.seed, kTagDup, i, jc.duplicatePpm)) {
                    const std::uint32_t pick = static_cast<std::uint32_t>(uniform(s.seed, kTagDupPick, i, recentCount[c]));
                    a.dedupeId = recent[c][pick];
                } else {
                    recent[c][recentHead[c]] = i;
                    recentHead[c] = (recentHead[c] + 1u) % kRecentIds;
                    if (recentCount[c] < kRecentIds) ++recentCount[c];
                }
            }
        }
        if (pass == 0) {
            const Status st = arrivals_.allocate(n == 0 ? 1 : n);
            if (st != Status::Ok) return st;
        }
        count_ = n;
    }
    hash_ = compute_hash();
    return Status::Ok;
}

Status Trace::assign(const Scenario& s, const Arrival* arrivals, std::uint32_t n) {
    seed_ = s.seed;
    for (std::uint32_t c = 0; c < kMaxClasses; ++c) classes_[c] = s.classes[c];
    const Status st = arrivals_.allocate(n == 0 ? 1 : n);
    if (st != Status::Ok) return st;
    for (std::uint32_t i = 0; i < n; ++i) {
        if (arrivals[i].cls >= s.classCount) return Status::InvalidArgument;
        if (i > 0 && arrivals[i].time < arrivals[i - 1].time) return Status::InvalidArgument;
        if (arrivals[i].estMs == 0 || arrivals[i].deadline < arrivals[i].time) return Status::InvalidArgument;
        arrivals_[i] = arrivals[i];
        arrivals_[i].id = i;
        if (arrivals_[i].dedupeId > i) arrivals_[i].dedupeId = i;
    }
    count_ = n;
    hash_ = compute_hash();
    return Status::Ok;
}

std::uint32_t Trace::true_service(std::uint32_t id, std::uint32_t attempt) const {
    const JobClass& c = classes_[arrivals_[id].cls];
    const std::uint64_t idx = (static_cast<std::uint64_t>(id) << 4) | attempt;
    return c.serviceMinMs + static_cast<std::uint32_t>(uniform(seed_, kTagService, idx, c.serviceMaxMs - c.serviceMinMs + 1u));
}

bool Trace::attempt_fails(std::uint32_t id, std::uint32_t attempt) const {
    const JobClass& c = classes_[arrivals_[id].cls];
    if (c.failurePpm == 0) return false;
    return chance_ppm(seed_, kTagFail, (static_cast<std::uint64_t>(id) << 4) | attempt, c.failurePpm);
}

std::uint32_t Trace::retry_jitter(std::uint32_t id, std::uint32_t attempt) const {
    return static_cast<std::uint32_t>(uniform(seed_, kTagJitter, (static_cast<std::uint64_t>(id) << 4) | attempt, 26));
}

std::uint64_t Trace::compute_hash() const {
    Fnv1a64 h;
    h.add_u32(kTraceGeneratorVersion);
    h.add_u64(seed_);
    h.add_u32(count_);
    for (std::uint32_t i = 0; i < count_; ++i) {
        const Arrival& a = arrivals_[i];
        h.add_i64(a.time);
        h.add_i64(a.deadline);
        h.add_u32(a.dedupeId);
        h.add_u32(a.coalesceKey);
        h.add_u32(a.value);
        h.add_u32(a.estMs);
        h.add_byte(a.cls);
    }
    return h.value();
}

}  // namespace sim
}  // namespace surgeq
