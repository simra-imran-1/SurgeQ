// Scenario configuration: everything needed to reproduce a run, as integers.
//
// A scenario + seed fully determines the trace (arrivals, estimates, true
// service, failures). Policies only change what happens to that trace.
#ifndef SURGEQ_SIM_SCENARIO_HPP
#define SURGEQ_SIM_SCENARIO_HPP

#include <cstdint>

#include "surgeq/status.hpp"

namespace surgeq {
namespace sim {

constexpr std::uint32_t kMaxClasses = 16;
constexpr std::uint32_t kMaxPhases = 8;
constexpr std::uint32_t kMaxCapacityEvents = 8;
constexpr std::uint32_t kMaxWorkers = 32;
constexpr std::uint32_t kMaxNameLen = 24;

// Hard limits (validated before anything is computed).
constexpr std::int64_t kMaxHorizonMs = 3600000;      // 1 hour
constexpr std::uint32_t kMaxServiceMs = 60000;
constexpr std::uint32_t kMaxValue = 1000000;
constexpr std::uint32_t kMaxQueueCapacity = 50000;
constexpr std::uint32_t kMaxInteractiveQueue = 8192;  // D6
constexpr std::uint32_t kMaxRateMilli = 5000000;      // 5,000 arrivals/s per class
constexpr std::uint32_t kMaxArrivals = 1000000;
constexpr std::uint32_t kMaxRetries = 8;
constexpr std::uint32_t kMaxAlpha = 100000;
constexpr std::uint32_t kTraceGeneratorVersion = 1;   // D4

enum ClassFlags : std::uint32_t {
    kCritical = 1u << 0,     // eligible for urgent promotion (SurgeQ)
    kProtected = 1u << 1,    // never shed; waits in pending queue when full
    kCoalescible = 1u << 2,  // a newer job with the same key replaces a queued one
};

struct JobClass {
    char name[kMaxNameLen];      // display only, NUL-terminated
    std::uint32_t flags;
    std::uint32_t value;         // points for an on-time completion
    std::uint32_t deadlineMs;    // relative deadline
    std::uint32_t serviceMinMs;  // true per-attempt service, uniform [min, max]
    std::uint32_t serviceMaxMs;
    std::uint32_t estErrorPct;   // estimate = mean +/- up to this % (0..90)
    std::uint32_t ratePerSecMilli;  // baseline arrival rate x 1000
    std::uint32_t priority;      // static priority: lower number = served first
    std::uint32_t failurePpm;    // per-attempt failure probability, parts per million
    std::uint32_t maxRetries;    // extra attempts after a failure
    std::uint32_t coalesceKeys;  // number of distinct coalescing keys (coalescible only)
    std::uint32_t duplicatePpm;  // chance an arrival re-sends a recent id
    std::uint32_t waitTargetMs;  // starvation metric threshold (0 = deadline / 2)
};

// Multiplies every class's rate inside [startMs, endMs).
struct RatePhase {
    std::int64_t startMs;
    std::int64_t endMs;
    std::uint32_t multiplierPermille;  // 1000 = x1, 4000 = x4
};

// From atMs on, this many workers are available (outage / brownout / recovery).
struct CapacityEvent {
    std::int64_t atMs;
    std::uint32_t workers;
};

enum class Policy : std::uint8_t { Fifo = 0, Priority = 1, Edf = 2, Density = 3, SurgeQ = 4 };
constexpr std::uint32_t kPolicyCount = 5;
const char* policy_name(Policy p);

// SurgeQ knobs. In selection-only mode the SurgeQ interventions (eviction,
// predicted expiry, admission rejection) are off, so every policy shares the
// same admission and overflow rules and only the selection order differs.
struct PolicyParams {
    std::uint32_t alpha;             // aging, density units per ms (rho is x 2^16, D3)
    std::uint32_t urgencyWindowMs;   // promote critical jobs when slack <= this
    std::uint8_t fullMode;           // 1 = full SurgeQ, 0 = selection-only
    std::uint8_t predictedExpiry;    // full mode: drop non-protected jobs that can no longer make it
    std::uint8_t shedding;           // full mode: evict lowest-K resident when full
    std::uint8_t admission;          // full mode: reject by backlog estimate
    std::uint8_t expireProtected;    // full mode: predicted expiry also applies to protected jobs (D12)
};

struct Scenario {
    std::uint64_t seed;
    std::int64_t horizonMs;
    std::uint32_t workers;
    std::uint32_t queueCapacity;       // ready + retry-reserved slots
    std::uint32_t pendingCapacity;     // protected producer backpressure slots
    std::uint32_t pendingMaxWaitMs;
    std::uint32_t dedupeCapacity;      // recent ids remembered (0 = dedupe off)
    std::uint32_t classCount;
    JobClass classes[kMaxClasses];
    std::uint32_t phaseCount;
    RatePhase phases[kMaxPhases];
    std::uint32_t capacityEventCount;
    CapacityEvent capacityEvents[kMaxCapacityEvents];
    PolicyParams params;
    std::uint8_t interactive;          // 1 = browser limits (queue <= 8,192)
};

// Field-level error so the UI can point at the exact input.
struct ValidationError {
    const char* field;   // e.g. "classes.deadlineMs"
    std::int32_t index;  // class/phase/event index, -1 if not applicable
    const char* message;
};

// Returns Ok, or InvalidArgument with *err filled.
Status validate(const Scenario& s, ValidationError* err);

// Expected arrivals over the horizon (rounded), for the editor and limits.
std::uint64_t expected_arrivals(const Scenario& s);

enum class PresetId : std::uint8_t { Dispatch = 0, Checkout = 1, AlertStorm = 2 };
constexpr std::uint32_t kPresetCount = 3;
const char* preset_name(PresetId id);
// Fills s with a curated synthetic scenario (seed 42).
void load_preset(PresetId id, Scenario* s);

}  // namespace sim
}  // namespace surgeq

#endif  // SURGEQ_SIM_SCENARIO_HPP
