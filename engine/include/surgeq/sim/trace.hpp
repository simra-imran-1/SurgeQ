// Deterministic workload ("trace") generator, version 1 (docs/DECISIONS.md D4).
//
// The trace is generated once per scenario and shared, read-only, by every
// policy in a comparison. Everything a policy may see (arrival time, class,
// deadline, value, estimate, keys) is stored per arrival. Hidden values (true
// service time and failure of each attempt) are drawn on demand from
// (seed, job id, attempt), so they are identical whichever policy asks and in
// whatever order.
//
// Arrivals: time is split into 10 ms buckets. For each bucket and class the
// expected count E is split into m Bernoulli micro-trials with probability
// E/m <= 0.05, compared as 32-bit integers. Each success becomes an arrival at
// a random offset inside the bucket. Within a bucket arrivals are ordered by
// (offset, class, trial), so trace order is chronological and stable.
#ifndef SURGEQ_SIM_TRACE_HPP
#define SURGEQ_SIM_TRACE_HPP

#include <cstdint>

#include "surgeq/buffer.hpp"
#include "surgeq/sim/scenario.hpp"
#include "surgeq/status.hpp"

namespace surgeq {
namespace sim {

struct Arrival {
    std::int64_t time;
    std::int64_t deadline;      // absolute
    std::uint32_t id;           // trace index
    std::uint32_t dedupeId;     // == id for originals; an earlier id for re-sends
    std::uint32_t coalesceKey;  // meaningful only for coalescible classes
    std::uint32_t value;
    std::uint32_t estMs;        // the scheduler sees this, never the true service
    std::uint8_t cls;
    std::uint8_t pad[3];
};

class Trace {
public:
    // Generates the trace for a validated scenario. Returns Full if the
    // arrival count exceeds maxArrivals.
    Status generate(const Scenario& s, std::uint32_t maxArrivals);

    // Builds a trace from explicit arrivals (CSV import / tests). Arrivals
    // must already be sorted by time; ids are reassigned to indices.
    Status assign(const Scenario& s, const Arrival* arrivals, std::uint32_t n);

    std::uint32_t size() const { return count_; }
    const Arrival& at(std::uint32_t i) const { return arrivals_[i]; }
    std::uint64_t hash() const { return hash_; }
    std::uint64_t seed() const { return seed_; }

    // Hidden per-attempt outcomes (attempt counts from 0).
    std::uint32_t true_service(std::uint32_t id, std::uint32_t attempt) const;
    bool attempt_fails(std::uint32_t id, std::uint32_t attempt) const;
    // Deterministic retry jitter in [0, 25] ms.
    std::uint32_t retry_jitter(std::uint32_t id, std::uint32_t attempt) const;

private:
    std::uint64_t compute_hash() const;

    Buffer<Arrival> arrivals_;
    std::uint32_t count_ = 0;
    std::uint64_t hash_ = 0;
    std::uint64_t seed_ = 0;
    JobClass classes_[kMaxClasses] = {};
};

}  // namespace sim
}  // namespace surgeq

#endif  // SURGEQ_SIM_TRACE_HPP
