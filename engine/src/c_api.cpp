// C ABI implementation. Handles index small fixed tables; every handle and
// length is checked. No exceptions cross this boundary (the engine has none).
#include "surgeq/c_api.h"

#include <cstring>
#include <new>

#include "surgeq/config.hpp"
#include "surgeq/hash.hpp"
#include "surgeq/hello.hpp"
#include "surgeq/sim/scenario.hpp"
#include "surgeq/sim/simulator.hpp"
#include "surgeq/sim/trace.hpp"

using surgeq::Status;
namespace sim = surgeq::sim;

namespace {

constexpr int kMaxScenarios = 16;
constexpr int kMaxRuns = 8;
constexpr std::uint32_t kMaxLanes = 4;
constexpr std::uint32_t kFrameMagic = 0x53514652u;  // "SQFR"
constexpr std::uint32_t kFrameVersion = 1;
constexpr std::uint32_t kFrameQueueMax = 64;
constexpr std::uint32_t kFrameHeapMax = 31;
constexpr std::uint32_t kFrameLogMax = 24;
constexpr std::uint32_t kInteractiveArrivalCap = 100000;

struct Run {
    sim::Scenario scenario;
    sim::Trace trace;
    sim::Simulator lanes[kMaxLanes];
    std::uint32_t laneCount;
};

sim::Scenario* gScenarios[kMaxScenarios] = {};
Run* gRuns[kMaxRuns] = {};

const char* gErrField = "";
const char* gErrMessage = "";
std::int32_t gErrIndex = -1;
char gHexBuffer[17];
char gNameBuffer[sim::kMaxNameLen];

void set_error(const char* field, std::int32_t index, const char* message) {
    gErrField = field;
    gErrIndex = index;
    gErrMessage = message;
}

std::uint64_t join64(std::uint32_t lo, std::uint32_t hi) {
    return (static_cast<std::uint64_t>(hi) << 32) | static_cast<std::uint64_t>(lo);
}

sim::Scenario* scenario_of(std::int32_t h) {
    return (h >= 1 && h <= kMaxScenarios) ? gScenarios[h - 1] : nullptr;
}
Run* run_of(std::int32_t h) {
    return (h >= 1 && h <= kMaxRuns) ? gRuns[h - 1] : nullptr;
}

// Sequential uint32 writer that never overruns the caller's buffer.
struct Writer {
    std::uint32_t* out;
    std::uint32_t cap;
    std::uint32_t n;
    bool overflow;
    void put(std::uint32_t v) {
        if (n < cap) out[n] = v;
        else overflow = true;
        ++n;
    }
    void put64(std::uint64_t v) {
        put(static_cast<std::uint32_t>(v & 0xFFFFFFFFu));
        put(static_cast<std::uint32_t>(v >> 32));
    }
};

std::uint32_t u32(std::uint64_t v) { return v > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<std::uint32_t>(v); }
std::uint32_t t32(std::int64_t v) { return v < 0 ? 0xFFFFFFFFu : u32(static_cast<std::uint64_t>(v)); }

// Pointer to the integer behind a field id, with its width.
struct FieldRef {
    void* p;
    int width;  // 1, 4 or 8 bytes
    bool isSigned;
};

FieldRef field_ref(sim::Scenario& s, std::uint32_t field, std::uint32_t index) {
    FieldRef none{nullptr, 0, false};
    if (field >= SQF_CLASS_FLAGS && field <= SQF_CLASS_WAIT_TARGET_MS) {
        if (index >= sim::kMaxClasses) return none;
        sim::JobClass& c = s.classes[index];
        switch (field) {
            case SQF_CLASS_FLAGS: return {&c.flags, 4, false};
            case SQF_CLASS_VALUE: return {&c.value, 4, false};
            case SQF_CLASS_DEADLINE_MS: return {&c.deadlineMs, 4, false};
            case SQF_CLASS_SERVICE_MIN_MS: return {&c.serviceMinMs, 4, false};
            case SQF_CLASS_SERVICE_MAX_MS: return {&c.serviceMaxMs, 4, false};
            case SQF_CLASS_EST_ERROR_PCT: return {&c.estErrorPct, 4, false};
            case SQF_CLASS_RATE_MILLI: return {&c.ratePerSecMilli, 4, false};
            case SQF_CLASS_PRIORITY: return {&c.priority, 4, false};
            case SQF_CLASS_FAILURE_PPM: return {&c.failurePpm, 4, false};
            case SQF_CLASS_MAX_RETRIES: return {&c.maxRetries, 4, false};
            case SQF_CLASS_COALESCE_KEYS: return {&c.coalesceKeys, 4, false};
            case SQF_CLASS_DUPLICATE_PPM: return {&c.duplicatePpm, 4, false};
            case SQF_CLASS_WAIT_TARGET_MS: return {&c.waitTargetMs, 4, false};
            default: return none;
        }
    }
    if (field >= SQF_PHASE_START_MS && field <= SQF_PHASE_MULTIPLIER_PERMILLE) {
        if (index >= sim::kMaxPhases) return none;
        sim::RatePhase& p = s.phases[index];
        if (field == SQF_PHASE_START_MS) return {&p.startMs, 8, true};
        if (field == SQF_PHASE_END_MS) return {&p.endMs, 8, true};
        return {&p.multiplierPermille, 4, false};
    }
    if (field == SQF_EVENT_AT_MS || field == SQF_EVENT_WORKERS) {
        if (index >= sim::kMaxCapacityEvents) return none;
        sim::CapacityEvent& e = s.capacityEvents[index];
        if (field == SQF_EVENT_AT_MS) return {&e.atMs, 8, true};
        return {&e.workers, 4, false};
    }
    switch (field) {
        case SQF_SEED: return {&s.seed, 8, false};
        case SQF_HORIZON_MS: return {&s.horizonMs, 8, true};
        case SQF_WORKERS: return {&s.workers, 4, false};
        case SQF_QUEUE_CAPACITY: return {&s.queueCapacity, 4, false};
        case SQF_PENDING_CAPACITY: return {&s.pendingCapacity, 4, false};
        case SQF_PENDING_MAX_WAIT_MS: return {&s.pendingMaxWaitMs, 4, false};
        case SQF_DEDUPE_CAPACITY: return {&s.dedupeCapacity, 4, false};
        case SQF_CLASS_COUNT: return {&s.classCount, 4, false};
        case SQF_PHASE_COUNT: return {&s.phaseCount, 4, false};
        case SQF_CAPACITY_EVENT_COUNT: return {&s.capacityEventCount, 4, false};
        case SQF_ALPHA: return {&s.params.alpha, 4, false};
        case SQF_URGENCY_WINDOW_MS: return {&s.params.urgencyWindowMs, 4, false};
        case SQF_FULL_MODE: return {&s.params.fullMode, 1, false};
        case SQF_PREDICTED_EXPIRY: return {&s.params.predictedExpiry, 1, false};
        case SQF_SHEDDING: return {&s.params.shedding, 1, false};
        case SQF_ADMISSION: return {&s.params.admission, 1, false};
        case SQF_INTERACTIVE: return {&s.interactive, 1, false};
        case SQF_EXPIRE_PROTECTED: return {&s.params.expireProtected, 1, false};
        default: return none;
    }
}

}  // namespace

extern "C" {

uint32_t sq_abi_version(void) { return surgeq::kAbiVersion; }

uint32_t sq_engine_version(void) {
    return surgeq::kEngineVersionMajor * 10000u + surgeq::kEngineVersionMinor * 100u + surgeq::kEngineVersionPatch;
}

int32_t sq_hello_hash(uint32_t seed_lo, uint32_t seed_hi, uint32_t n, uint32_t* out_lo, uint32_t* out_hi) {
    if (out_lo == nullptr || out_hi == nullptr) return SQ_INVALID_ARGUMENT;
    std::uint64_t h = 0;
    if (surgeq::hello_hash(join64(seed_lo, seed_hi), n, &h) != Status::Ok) return SQ_INVALID_ARGUMENT;
    *out_lo = static_cast<uint32_t>(h & 0xFFFFFFFFu);
    *out_hi = static_cast<uint32_t>(h >> 32);
    return SQ_OK;
}

const char* sq_hello_hash_hex(uint32_t seed_lo, uint32_t seed_hi, uint32_t n) {
    std::uint64_t h = 0;
    if (surgeq::hello_hash(join64(seed_lo, seed_hi), n, &h) != Status::Ok) {
        gHexBuffer[0] = '\0';
        return gHexBuffer;
    }
    surgeq::to_hex16(h, gHexBuffer);
    return gHexBuffer;
}

// ---------------------------------------------------------------- scenarios

int32_t sq_scenario_new(uint32_t preset) {
    if (preset >= sim::kPresetCount) return -SQ_INVALID_ARGUMENT;
    for (int i = 0; i < kMaxScenarios; ++i) {
        if (gScenarios[i] != nullptr) continue;
        gScenarios[i] = new (std::nothrow) sim::Scenario;
        if (gScenarios[i] == nullptr) return -SQ_CAPACITY_EXCEEDED;
        sim::load_preset(static_cast<sim::PresetId>(preset), gScenarios[i]);
        return i + 1;
    }
    return -SQ_CAPACITY_EXCEEDED;
}

int32_t sq_scenario_destroy(int32_t h) {
    sim::Scenario* s = scenario_of(h);
    if (s == nullptr) return SQ_BAD_HANDLE;
    delete s;
    gScenarios[h - 1] = nullptr;
    return SQ_OK;
}

int32_t sq_scenario_set(int32_t h, uint32_t field, uint32_t index, uint32_t lo, uint32_t hi) {
    sim::Scenario* s = scenario_of(h);
    if (s == nullptr) return SQ_BAD_HANDLE;
    const FieldRef f = field_ref(*s, field, index);
    if (f.p == nullptr) return SQ_INVALID_ARGUMENT;
    const std::uint64_t v = join64(lo, hi);
    if (f.width == 8) {
        std::memcpy(f.p, &v, 8);  // same bits for int64 and uint64
    } else if (f.width == 4) {
        if (hi != 0) return SQ_INVALID_ARGUMENT;
        std::memcpy(f.p, &lo, 4);
    } else {
        if (hi != 0 || lo > 255) return SQ_INVALID_ARGUMENT;
        const std::uint8_t b = static_cast<std::uint8_t>(lo);
        std::memcpy(f.p, &b, 1);
    }
    return SQ_OK;
}

int32_t sq_scenario_get(int32_t h, uint32_t field, uint32_t index, uint32_t* out_lo, uint32_t* out_hi) {
    sim::Scenario* s = scenario_of(h);
    if (s == nullptr) return SQ_BAD_HANDLE;
    if (out_lo == nullptr || out_hi == nullptr) return SQ_INVALID_ARGUMENT;
    const FieldRef f = field_ref(*s, field, index);
    if (f.p == nullptr) return SQ_INVALID_ARGUMENT;
    std::uint64_t v = 0;
    if (f.width == 8) {
        std::memcpy(&v, f.p, 8);
    } else if (f.width == 4) {
        std::uint32_t x = 0;
        std::memcpy(&x, f.p, 4);
        v = x;
    } else {
        std::uint8_t b = 0;
        std::memcpy(&b, f.p, 1);
        v = b;
    }
    *out_lo = static_cast<uint32_t>(v & 0xFFFFFFFFu);
    *out_hi = static_cast<uint32_t>(v >> 32);
    return SQ_OK;
}

int32_t sq_scenario_set_name(int32_t h, uint32_t cls, const char* utf8, uint32_t len) {
    sim::Scenario* s = scenario_of(h);
    if (s == nullptr) return SQ_BAD_HANDLE;
    if (cls >= sim::kMaxClasses || (utf8 == nullptr && len != 0)) return SQ_INVALID_ARGUMENT;
    if (len >= sim::kMaxNameLen) return SQ_INVALID_ARGUMENT;
    std::memset(s->classes[cls].name, 0, sim::kMaxNameLen);
    if (len) std::memcpy(s->classes[cls].name, utf8, len);
    return SQ_OK;
}

const char* sq_scenario_get_name(int32_t h, uint32_t cls) {
    sim::Scenario* s = scenario_of(h);
    gNameBuffer[0] = '\0';
    if (s == nullptr || cls >= sim::kMaxClasses) return gNameBuffer;
    std::memcpy(gNameBuffer, s->classes[cls].name, sim::kMaxNameLen);
    gNameBuffer[sim::kMaxNameLen - 1] = '\0';
    return gNameBuffer;
}

int32_t sq_scenario_validate(int32_t h) {
    sim::Scenario* s = scenario_of(h);
    if (s == nullptr) return SQ_BAD_HANDLE;
    sim::ValidationError e{"", -1, ""};
    if (sim::validate(*s, &e) != Status::Ok) {
        set_error(e.field, e.index, e.message);
        return SQ_INVALID_CONFIG;
    }
    set_error("", -1, "");
    return SQ_OK;
}

uint32_t sq_scenario_expected_arrivals(int32_t h) {
    sim::Scenario* s = scenario_of(h);
    return s == nullptr ? 0 : u32(sim::expected_arrivals(*s));
}

const char* sq_last_error_field(void) { return gErrField; }
const char* sq_last_error_message(void) { return gErrMessage; }
int32_t sq_last_error_index(void) { return gErrIndex; }

// ---------------------------------------------------------------- runs

int32_t sq_run_new(int32_t scenario, const uint32_t* policies, uint32_t laneCount) {
    sim::Scenario* s = scenario_of(scenario);
    if (s == nullptr) return -SQ_BAD_HANDLE;
    if (policies == nullptr || laneCount == 0 || laneCount > kMaxLanes) return -SQ_INVALID_ARGUMENT;
    for (std::uint32_t i = 0; i < laneCount; ++i) {
        if (policies[i] >= sim::kPolicyCount) return -SQ_INVALID_ARGUMENT;
    }
    if (sq_scenario_validate(scenario) != SQ_OK) return -SQ_INVALID_CONFIG;
    int slot = -1;
    for (int i = 0; i < kMaxRuns; ++i) {
        if (gRuns[i] == nullptr) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return -SQ_CAPACITY_EXCEEDED;
    Run* r = new (std::nothrow) Run;
    if (r == nullptr) return -SQ_CAPACITY_EXCEEDED;
    r->scenario = *s;
    r->laneCount = laneCount;
    const std::uint32_t cap = s->interactive ? kInteractiveArrivalCap : sim::kMaxArrivals;
    if (r->trace.generate(r->scenario, cap) != Status::Ok) {
        set_error("classes.ratePerSecMilli", -1, "too many arrivals for one run");
        delete r;
        return -SQ_CAPACITY_EXCEEDED;
    }
    for (std::uint32_t i = 0; i < laneCount; ++i) {
        if (r->lanes[i].init(r->scenario, &r->trace, static_cast<sim::Policy>(policies[i])) != Status::Ok) {
            set_error("memory", -1, "could not allocate simulator state");
            delete r;
            return -SQ_CAPACITY_EXCEEDED;
        }
    }
    gRuns[slot] = r;
    return slot + 1;
}

int32_t sq_run_destroy(int32_t h) {
    Run* r = run_of(h);
    if (r == nullptr) return SQ_BAD_HANDLE;
    delete r;
    gRuns[h - 1] = nullptr;
    return SQ_OK;
}

int32_t sq_run_step_to(int32_t h, uint32_t target) {
    Run* r = run_of(h);
    if (r == nullptr) return SQ_BAD_HANDLE;
    for (std::uint32_t i = 0; i < r->laneCount; ++i) {
        if (r->lanes[i].step_to(static_cast<std::int64_t>(target)) != Status::Ok) return SQ_ERROR;
    }
    return SQ_OK;
}

uint32_t sq_run_now(int32_t h) {
    Run* r = run_of(h);
    if (r == nullptr) return 0;
    const std::int64_t now = r->lanes[0].now();
    return now < 0 ? 0 : t32(now);  // 0 before the first step, not the "none" sentinel
}

uint32_t sq_run_horizon(int32_t h) {
    Run* r = run_of(h);
    return r == nullptr ? 0 : t32(r->scenario.horizonMs);
}

uint32_t sq_run_trace_size(int32_t h) {
    Run* r = run_of(h);
    return r == nullptr ? 0 : r->trace.size();
}

int32_t sq_run_trace_hash(int32_t h, uint32_t* lo, uint32_t* hi) {
    Run* r = run_of(h);
    if (r == nullptr) return SQ_BAD_HANDLE;
    if (lo == nullptr || hi == nullptr) return SQ_INVALID_ARGUMENT;
    *lo = static_cast<uint32_t>(r->trace.hash() & 0xFFFFFFFFu);
    *hi = static_cast<uint32_t>(r->trace.hash() >> 32);
    return SQ_OK;
}

int32_t sq_run_result_hash(int32_t h, uint32_t lane, uint32_t* lo, uint32_t* hi) {
    Run* r = run_of(h);
    if (r == nullptr) return SQ_BAD_HANDLE;
    if (lane >= r->laneCount || lo == nullptr || hi == nullptr) return SQ_INVALID_ARGUMENT;
    const std::uint64_t v = r->lanes[lane].result_hash();
    *lo = static_cast<uint32_t>(v & 0xFFFFFFFFu);
    *hi = static_cast<uint32_t>(v >> 32);
    return SQ_OK;
}

int32_t sq_run_frame(int32_t h, uint32_t lane, uint32_t* out, uint32_t cap) {
    Run* r = run_of(h);
    if (r == nullptr) return -SQ_BAD_HANDLE;
    if (lane >= r->laneCount || out == nullptr) return -SQ_INVALID_ARGUMENT;
    const sim::Simulator& s = r->lanes[lane];
    const sim::Scenario& sc = r->scenario;
    const sim::Metrics& m = s.metrics();
    const sim::Summary sum = s.summary();
    Writer w{out, cap, 0, false};
    // Header (48 words).
    w.put(kFrameMagic);
    w.put(kFrameVersion);
    w.put64(static_cast<std::uint64_t>(s.now() < 0 ? 0 : s.now()));
    w.put(static_cast<std::uint32_t>(s.policy()));
    w.put(s.ready_count());
    w.put(s.pending_count());
    w.put(s.running_count());
    w.put(s.queue_depth() - s.ready_count());  // retry-wait
    w.put(sc.workers);
    w.put(sc.classCount);
    w.put(sc.queueCapacity);
    w.put(u32(sum.valueDeliveredPpm));
    w.put(u32(sum.deadlineHitPpm));
    w.put(u32(sum.utilizationPpm));
    w.put(u32(sum.latencyP50));
    w.put(u32(sum.latencyP95));
    w.put(u32(sum.latencyP99));
    w.put(sum.hasLatency ? 1u : 0u);
    w.put64(sum.onTimeValue);
    w.put64(sum.eligibleOfferedValue);
    w.put(u32(m.total.offered));
    w.put(m.maxQueueDepth);
    w.put(u32(m.evictions));
    w.put(u32(m.promotions));
    w.put(u32(m.total.attemptsStarted));
    for (std::uint32_t k = 0; k < sim::kOutcomeCount; ++k) w.put(u32(m.total.outcomes[k]));  // words 28..40
    w.put64(s.log_total());
    w.put(s.series_size());
    w.put(s.finished() ? 1u : 0u);
    w.put(0);
    w.put(0);
    w.put(0);
    // Workers: 6 words each.
    for (std::uint32_t i = 0; i < sc.workers; ++i) {
        const sim::WorkerView v = s.worker(i);
        w.put(static_cast<std::uint32_t>(v.busy) | (static_cast<std::uint32_t>(v.enabled) << 1) |
              (static_cast<std::uint32_t>(v.draining) << 2));
        w.put(v.jobId);
        w.put(v.busy ? r->trace.at(v.jobId).cls : 0u);
        w.put(t32(v.startMs));
        w.put(t32(v.finishMs));
        w.put(0);
    }
    // Classes: 8 words each.
    for (std::uint32_t c = 0; c < sc.classCount; ++c) {
        const sim::ClassMetrics& k = m.perClass[c];
        auto o = [&](sim::Outcome x) { return k.outcomes[static_cast<int>(x)]; };
        std::uint64_t inflight = 0;
        for (int st = 1; st <= 4; ++st) inflight += k.inFlight[st];
        const std::uint64_t shed = o(sim::Outcome::ShedIncoming) + o(sim::Outcome::ShedResident);
        const std::uint64_t expired = o(sim::Outcome::ExpiredActual) + o(sim::Outcome::ExpiredPredicted);
        const std::uint64_t merged = o(sim::Outcome::Duplicate) + o(sim::Outcome::Coalesced);
        const std::uint64_t other = k.offered - o(sim::Outcome::OnTime) - o(sim::Outcome::Late) - shed - expired - merged - inflight;
        w.put(u32(k.offered));
        w.put(u32(o(sim::Outcome::OnTime)));
        w.put(u32(o(sim::Outcome::Late)));
        w.put(u32(shed));
        w.put(u32(expired));
        w.put(u32(merged));
        w.put(u32(other));
        w.put(u32(inflight));
    }
    // Queue sample in serve order (approximate for heaps): count + 2 words each.
    std::uint32_t ids[kFrameQueueMax];
    const std::uint32_t q = s.peek_order(ids, kFrameQueueMax);
    w.put(q);
    for (std::uint32_t i = 0; i < q; ++i) {
        w.put(ids[i]);
        w.put(r->trace.at(ids[i]).cls);
    }
    // Heap X-ray: actual array order of the selection heap(s).
    std::uint32_t hid[kFrameHeapMax];
    std::uint8_t urg[kFrameHeapMax];
    const std::uint32_t hn = s.heap_view(hid, kFrameHeapMax, urg);
    w.put(hn);
    for (std::uint32_t i = 0; i < hn; ++i) {
        w.put(hid[i]);
        w.put(static_cast<std::uint32_t>(r->trace.at(hid[i]).cls) | (static_cast<std::uint32_t>(urg[i]) << 8));
    }
    // Most recent log records, oldest first: 4 words each.
    const std::uint32_t ln = s.log_size() < kFrameLogMax ? s.log_size() : kFrameLogMax;
    w.put(ln);
    for (std::uint32_t i = s.log_size() - ln; i < s.log_size(); ++i) {
        const sim::LogRecord* rec = s.log_at(i);
        w.put(t32(rec->time));
        w.put(rec->id);
        w.put(static_cast<std::uint32_t>(rec->kind) | (static_cast<std::uint32_t>(rec->outcome) << 8) |
              (static_cast<std::uint32_t>(rec->attempt) << 16) | (static_cast<std::uint32_t>(rec->worker) << 24));
        w.put(rec->kind == sim::LogKind::Capacity ? 0xFFu : static_cast<std::uint32_t>(r->trace.at(rec->id).cls));
    }
    if (w.overflow) return -SQ_BUFFER_TOO_SMALL;
    return static_cast<int32_t>(w.n);
}

int32_t sq_run_series(int32_t h, uint32_t lane, uint32_t from, uint32_t* out, uint32_t maxPoints) {
    Run* r = run_of(h);
    if (r == nullptr) return -SQ_BAD_HANDLE;
    if (lane >= r->laneCount || out == nullptr) return -SQ_INVALID_ARGUMENT;
    const sim::Simulator& s = r->lanes[lane];
    Writer w{out, maxPoints * 8u, 0, false};
    std::uint32_t n = 0;
    for (std::uint32_t i = from; i < s.series_size() && n < maxPoints; ++i, ++n) {
        const sim::SeriesPoint& p = s.series_at(i);
        w.put(t32(p.time));
        w.put(p.queueDepth);
        w.put(p.pending);
        w.put(p.busyWorkers | (p.enabledWorkers << 16));
        w.put64(p.onTimeValue);
        w.put64(p.eligibleOfferedValue);
    }
    return static_cast<int32_t>(n);
}

int32_t sq_run_job(int32_t h, uint32_t lane, uint32_t id, uint32_t* out, uint32_t cap) {
    Run* r = run_of(h);
    if (r == nullptr) return -SQ_BAD_HANDLE;
    if (lane >= r->laneCount || out == nullptr || id >= r->trace.size()) return -SQ_INVALID_ARGUMENT;
    const sim::Simulator& s = r->lanes[lane];
    const sim::Arrival& a = r->trace.at(id);
    Writer w{out, cap, 0, false};
    const std::uint32_t attempts = s.attempts_of(id);
    w.put(t32(a.time));
    w.put(t32(a.deadline));
    w.put(a.value);
    w.put(a.estMs);
    w.put(a.cls);
    w.put(a.dedupeId);
    w.put(a.coalesceKey);
    w.put(static_cast<std::uint32_t>(s.outcome_of(id)));
    w.put(t32(s.end_time_of(id)));
    w.put(attempts);
    // True service is revealed only once an attempt has started.
    w.put(attempts > 0 ? r->trace.true_service(id, 0) : 0u);
    w.put(attempts > 0 && r->trace.attempt_fails(id, 0) ? 1u : 0u);
    if (w.overflow) return -SQ_BUFFER_TOO_SMALL;
    return static_cast<int32_t>(w.n);
}

void* sq_alloc(uint32_t bytes) { return new (std::nothrow) unsigned char[bytes == 0 ? 1 : bytes]; }
void sq_free(void* p) { delete[] static_cast<unsigned char*>(p); }

}  // extern "C"
