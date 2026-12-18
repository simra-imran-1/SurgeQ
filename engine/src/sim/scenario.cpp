#include "surgeq/sim/scenario.hpp"

#include <cstring>

namespace surgeq {
namespace sim {

const char* policy_name(Policy p) {
    switch (p) {
        case Policy::Fifo: return "FIFO";
        case Policy::Priority: return "Priority";
        case Policy::Edf: return "EDF";
        case Policy::Density: return "Density";
        case Policy::SurgeQ: return "SurgeQ";
    }
    return "?";
}

namespace {

Status fail(ValidationError* err, const char* field, std::int32_t index, const char* message) {
    if (err != nullptr) {
        err->field = field;
        err->index = index;
        err->message = message;
    }
    return Status::InvalidArgument;
}

}  // namespace

Status validate(const Scenario& s, ValidationError* err) {
    if (s.horizonMs < 1 || s.horizonMs > kMaxHorizonMs) return fail(err, "horizonMs", -1, "must be 1..3,600,000 ms");
    if (s.workers < 1 || s.workers > kMaxWorkers) return fail(err, "workers", -1, "must be 1..32");
    const std::uint32_t qMax = s.interactive ? kMaxInteractiveQueue : kMaxQueueCapacity;
    if (s.queueCapacity < 1 || s.queueCapacity > qMax)
        return fail(err, "queueCapacity", -1, s.interactive ? "must be 1..8,192 in the browser" : "must be 1..50,000");
    if (s.pendingCapacity > qMax) return fail(err, "pendingCapacity", -1, "too large");
    if (s.pendingMaxWaitMs > kMaxHorizonMs) return fail(err, "pendingMaxWaitMs", -1, "too large");
    if (s.dedupeCapacity > 1000000) return fail(err, "dedupeCapacity", -1, "must be 0..1,000,000");
    if (s.classCount < 1 || s.classCount > kMaxClasses) return fail(err, "classCount", -1, "must be 1..16");
    for (std::uint32_t i = 0; i < s.classCount; ++i) {
        const JobClass& c = s.classes[i];
        const std::int32_t ix = static_cast<std::int32_t>(i);
        if (c.value > kMaxValue) return fail(err, "classes.value", ix, "must be 0..1,000,000");
        if (c.deadlineMs < 1 || c.deadlineMs > kMaxHorizonMs) return fail(err, "classes.deadlineMs", ix, "must be 1..3,600,000 ms");
        if (c.serviceMinMs < 1 || c.serviceMinMs > kMaxServiceMs) return fail(err, "classes.serviceMinMs", ix, "must be 1..60,000 ms");
        if (c.serviceMaxMs < c.serviceMinMs || c.serviceMaxMs > kMaxServiceMs)
            return fail(err, "classes.serviceMaxMs", ix, "must be >= serviceMinMs and <= 60,000 ms");
        if (c.estErrorPct > 90) return fail(err, "classes.estErrorPct", ix, "must be 0..90");
        if (c.ratePerSecMilli > kMaxRateMilli) return fail(err, "classes.ratePerSecMilli", ix, "max 5,000 arrivals/s");
        if (c.failurePpm > 1000000) return fail(err, "classes.failurePpm", ix, "must be 0..1,000,000");
        if (c.maxRetries > kMaxRetries) return fail(err, "classes.maxRetries", ix, "must be 0..8");
        if (c.duplicatePpm > 1000000) return fail(err, "classes.duplicatePpm", ix, "must be 0..1,000,000");
        if ((c.flags & kCoalescible) != 0 && (c.coalesceKeys < 1 || c.coalesceKeys > 1000000))
            return fail(err, "classes.coalesceKeys", ix, "coalescible classes need 1..1,000,000 keys");
        if ((c.flags & kCoalescible) != 0 && (c.flags & kProtected) != 0)
            return fail(err, "classes.flags", ix, "protected classes cannot be coalescible (v1)");
        if (c.flags > (kCritical | kProtected | kCoalescible)) return fail(err, "classes.flags", ix, "unknown flag");
        if (c.waitTargetMs > kMaxHorizonMs) return fail(err, "classes.waitTargetMs", ix, "too large");
        if (c.name[kMaxNameLen - 1] != '\0') return fail(err, "classes.name", ix, "name too long");
    }
    if (s.phaseCount > kMaxPhases) return fail(err, "phaseCount", -1, "max 8 phases");
    for (std::uint32_t i = 0; i < s.phaseCount; ++i) {
        const RatePhase& p = s.phases[i];
        if (p.startMs < 0 || p.endMs <= p.startMs || p.endMs > kMaxHorizonMs)
            return fail(err, "phases", static_cast<std::int32_t>(i), "need 0 <= start < end <= horizon");
        if (p.multiplierPermille > 20000) return fail(err, "phases.multiplierPermille", static_cast<std::int32_t>(i), "max x20");
        if (i > 0 && p.startMs < s.phases[i - 1].endMs)
            return fail(err, "phases", static_cast<std::int32_t>(i), "phases must be in time order and not overlap");
    }
    if (s.capacityEventCount > kMaxCapacityEvents) return fail(err, "capacityEventCount", -1, "max 8 events");
    for (std::uint32_t i = 0; i < s.capacityEventCount; ++i) {
        const CapacityEvent& e = s.capacityEvents[i];
        if (e.atMs < 0 || e.atMs > kMaxHorizonMs) return fail(err, "capacityEvents.atMs", static_cast<std::int32_t>(i), "out of range");
        if (e.workers > s.workers) return fail(err, "capacityEvents.workers", static_cast<std::int32_t>(i), "cannot exceed workers");
        if (i > 0 && e.atMs < s.capacityEvents[i - 1].atMs)
            return fail(err, "capacityEvents.atMs", static_cast<std::int32_t>(i), "must be in time order");
    }
    if (s.params.alpha > kMaxAlpha) return fail(err, "params.alpha", -1, "must be 0..100,000");
    if (s.params.urgencyWindowMs > kMaxHorizonMs) return fail(err, "params.urgencyWindowMs", -1, "too large");
    const std::uint64_t expected = expected_arrivals(s);
    const std::uint64_t cap = s.interactive ? 100000u : kMaxArrivals;
    if (expected > cap)
        return fail(err, "classes.ratePerSecMilli", -1,
                    s.interactive ? "more than 100,000 expected arrivals: lower rates or horizon"
                                  : "more than 1,000,000 expected arrivals: lower rates or horizon");
    return Status::Ok;
}

std::uint64_t expected_arrivals(const Scenario& s) {
    // Integrate rate x multiplier over the horizon in 10 ms buckets, exactly
    // as the generator does, in units of 1e-6 arrivals.
    std::uint64_t perMsMilliTotal = 0;  // sum of rates in arrivals/s x 1000
    for (std::uint32_t i = 0; i < s.classCount && i < kMaxClasses; ++i) perMsMilliTotal += s.classes[i].ratePerSecMilli;
    // Base: rate * horizon. Phases add (mult - 1000) over their overlap.
    std::int64_t horizon = s.horizonMs < 0 ? 0 : s.horizonMs;
    // arrivals = sum over ms of rateMilli/1000/1000 * mult/1000
    std::uint64_t milliArrivalsPermille = static_cast<std::uint64_t>(horizon) * perMsMilliTotal * 1000u;
    for (std::uint32_t i = 0; i < s.phaseCount && i < kMaxPhases; ++i) {
        const RatePhase& p = s.phases[i];
        std::int64_t a = p.startMs < 0 ? 0 : p.startMs, b = p.endMs < horizon ? p.endMs : horizon;
        if (b <= a) continue;
        const std::uint64_t len = static_cast<std::uint64_t>(b - a);
        if (p.multiplierPermille >= 1000)
            milliArrivalsPermille += len * perMsMilliTotal * (p.multiplierPermille - 1000u);
        else
            milliArrivalsPermille -= len * perMsMilliTotal * (1000u - p.multiplierPermille);
    }
    return (milliArrivalsPermille + 500000000u) / 1000000000u;
}

const char* preset_name(PresetId id) {
    switch (id) {
        case PresetId::Dispatch: return "Emergency dispatch (synthetic)";
        case PresetId::Checkout: return "Checkout flash sale (synthetic)";
        case PresetId::AlertStorm: return "Alert storm (synthetic)";
    }
    return "?";
}

namespace {

JobClass make_class(const char* name, std::uint32_t flags, std::uint32_t value, std::uint32_t deadline, std::uint32_t smin,
                    std::uint32_t smax, std::uint32_t ratePerSec, std::uint32_t priority) {
    JobClass c;
    std::memset(&c, 0, sizeof(c));
    std::strncpy(c.name, name, kMaxNameLen - 1);
    c.flags = flags;
    c.value = value;
    c.deadlineMs = deadline;
    c.serviceMinMs = smin;
    c.serviceMaxMs = smax;
    c.estErrorPct = 20;
    c.ratePerSecMilli = ratePerSec * 1000u;
    c.priority = priority;
    return c;
}

void base(Scenario* s) {
    std::memset(s, 0, sizeof(*s));
    s->seed = 42;
    s->horizonMs = 60000;
    s->workers = 4;
    s->queueCapacity = 64;
    s->pendingCapacity = 128;
    s->pendingMaxWaitMs = 2000;
    s->dedupeCapacity = 10000;
    s->interactive = 1;
    s->params.alpha = 4;            // rho units per ms of age (rho is x 65536)
    s->params.urgencyWindowMs = 100;
    s->params.fullMode = 1;
    s->params.predictedExpiry = 1;
    s->params.shedding = 1;
    s->params.admission = 0;
    s->params.expireProtected = 1;
}

}  // namespace

void load_preset(PresetId id, Scenario* s) {
    base(s);
    switch (id) {
        case PresetId::Dispatch: {
            s->classCount = 3;
            s->classes[0] = make_class("Dispatch request", kCritical, 100, 250, 80, 120, 5, 0);
            s->classes[0].failurePpm = 20000;
            s->classes[0].maxRetries = 2;
            s->classes[1] = make_class("Location ping", kCoalescible, 2, 500, 15, 25, 10, 1);
            s->classes[1].coalesceKeys = 12;
            s->classes[2] = make_class("Paperwork", 0, 10, 2000, 100, 200, 5, 2);
            s->classes[2].failurePpm = 10000;
            s->classes[2].maxRetries = 1;
            s->phaseCount = 1;
            s->phases[0] = RatePhase{15000, 30000, 4000};  // surge x4
            s->capacityEventCount = 2;
            s->capacityEvents[0] = CapacityEvent{40000, 2};  // two units go offline
            s->capacityEvents[1] = CapacityEvent{45000, 4};
            break;
        }
        case PresetId::Checkout: {
            s->classCount = 4;
            s->classes[0] = make_class("Payment", kProtected | kCritical, 50, 1000, 50, 150, 8, 0);
            s->classes[0].failurePpm = 30000;
            s->classes[0].maxRetries = 3;
            s->classes[1] = make_class("Inventory hold", 0, 20, 500, 20, 60, 15, 1);
            s->classes[2] = make_class("Confirmation email", 0, 3, 3000, 40, 100, 6, 2);
            s->classes[3] = make_class("Analytics event", 0, 1, 5000, 30, 80, 20, 3);
            s->phaseCount = 1;
            s->phases[0] = RatePhase{20000, 40000, 3000};  // flash sale x3
            break;
        }
        case PresetId::AlertStorm: {
            s->workers = 3;
            s->classCount = 3;
            s->classes[0] = make_class("On-call page", kCritical, 200, 300, 30, 60, 2, 0);
            s->classes[1] = make_class("Alert", 0, 1, 1000, 10, 30, 60, 1);
            s->classes[1].duplicatePpm = 600000;  // 60% re-sends of a recent alert
            s->classes[2] = make_class("Metric batch", 0, 2, 2000, 20, 40, 30, 2);
            s->phaseCount = 1;
            s->phases[0] = RatePhase{10000, 30000, 3000};
            break;
        }
    }
}

}  // namespace sim
}  // namespace surgeq
