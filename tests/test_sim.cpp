// Simulator: hand-calculated tiny traces for each rule, then property tests
// (conservation, determinism, chunked stepping == one-shot) over many seeds.
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "surgeq/sim/scenario.hpp"
#include "surgeq/sim/simulator.hpp"
#include "surgeq/sim/trace.hpp"
#include "test_support.hpp"

using namespace surgeq;
using namespace surgeq::sim;

namespace {

// One class, fixed service, 1 worker, roomy queue. Tests then tweak it.
std::unique_ptr<Scenario> tiny(std::uint32_t classes = 1) {
    auto s = std::make_unique<Scenario>();
    std::memset(s.get(), 0, sizeof(Scenario));
    s->seed = 1;
    s->horizonMs = 10000;
    s->workers = 1;
    s->queueCapacity = 16;
    s->pendingCapacity = 4;
    s->pendingMaxWaitMs = 1000;
    s->dedupeCapacity = 100;
    s->interactive = 1;
    s->classCount = classes;
    for (std::uint32_t c = 0; c < classes; ++c) {
        JobClass& k = s->classes[c];
        k.value = 10;
        k.deadlineMs = 1000;
        k.serviceMinMs = k.serviceMaxMs = 100;
        k.priority = c;
    }
    s->params.alpha = 0;
    s->params.urgencyWindowMs = 0;
    s->params.fullMode = 1;
    s->params.shedding = 1;
    s->params.predictedExpiry = 0;
    return s;
}

Arrival A(std::int64_t t, std::uint8_t cls, std::int64_t deadline, std::uint32_t value, std::uint32_t est = 100,
          std::uint32_t key = 0, std::uint32_t dedupe = 0xFFFFFFFFu) {
    Arrival a;
    std::memset(&a, 0, sizeof a);
    a.time = t;
    a.cls = cls;
    a.deadline = deadline;
    a.value = value;
    a.estMs = est;
    a.coalesceKey = key;
    a.dedupeId = dedupe;  // > index means "original" after assign()
    return a;
}

struct Run {
    Trace trace;
    Simulator sim;
    bool ok = false;
    Run(const Scenario& s, const std::vector<Arrival>& arrivals, Policy p) {
        ok = trace.assign(s, arrivals.data(), static_cast<std::uint32_t>(arrivals.size())) == Status::Ok &&
             sim.init(s, &trace, p) == Status::Ok && sim.run_to_end() == Status::Ok && sim.check_conservation();
    }
    Outcome out(std::uint32_t id) const { return sim.outcome_of(id); }
    std::int64_t end(std::uint32_t id) const { return sim.end_time_of(id); }
};

}  // namespace

TEST(fifo_vs_edf_order) {
    auto s = tiny();
    // Job 0 occupies the worker 0..100. Jobs 1 and 2 wait; 2 has the earlier deadline.
    std::vector<Arrival> v = {A(0, 0, 1000, 10), A(10, 0, 900, 10), A(20, 0, 500, 10)};
    Run fifo(*s, v, Policy::Fifo), edf(*s, v, Policy::Edf);
    REQUIRE(fifo.ok && edf.ok);
    CHECK(fifo.end(1) == 200 && fifo.end(2) == 300);
    CHECK(edf.end(2) == 200 && edf.end(1) == 300);
    for (std::uint32_t i = 0; i < 3; ++i) CHECK(fifo.out(i) == Outcome::OnTime && edf.out(i) == Outcome::OnTime);
}

// Regression: a stale FIFO ring entry must not match a new job that reuses
// the same slab slot (found via the web Arena's queue view).
TEST(fifo_ignores_stale_entries_after_slot_reuse) {
    auto s = tiny();
    // 0 runs 0..100. A (#1) expires at 11 and frees its slot; C (#2) waits;
    // B (#3) arrives at 20 and reuses A's slot. FIFO must serve C before B.
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 10, 10), A(2, 0, 5000, 10), A(20, 0, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(1) == Outcome::ExpiredActual);
    CHECK(r.end(2) == 200 && r.end(3) == 300);
}

TEST(priority_and_density_order) {
    auto s = tiny(2);
    s->classes[1].priority = 0;  // class 1 more important by rank
    s->classes[0].priority = 5;
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(10, 0, 5000, 50, 100), A(20, 1, 5000, 1, 100)};
    Run pr(*s, v, Policy::Priority), de(*s, v, Policy::Density);
    REQUIRE(pr.ok && de.ok);
    CHECK(pr.end(2) == 200 && pr.end(1) == 300);  // rank wins
    CHECK(de.end(1) == 200 && de.end(2) == 300);  // value/est wins
}

TEST(finishing_exactly_at_deadline_is_on_time) {
    auto s = tiny();
    std::vector<Arrival> v = {A(0, 0, 100, 10), A(0, 0, 199, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(0) == Outcome::OnTime && r.end(0) == 100);
    CHECK(r.out(1) == Outcome::Late && r.end(1) == 200);  // started at 100 <= 199, finished late
}

TEST(queued_job_expires_one_ms_after_deadline) {
    auto s = tiny();
    std::vector<Arrival> v = {A(0, 0, 1000, 10), A(1, 0, 50, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(1) == Outcome::ExpiredActual && r.end(1) == 51);
}

TEST(drop_tail_when_full) {
    auto s = tiny();
    s->queueCapacity = 2;
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 5000, 10), A(2, 0, 5000, 10), A(3, 0, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    // 0 runs, 1 and 2 fill the queue, 3 is shed.
    CHECK(r.out(3) == Outcome::ShedIncoming && r.end(3) == 3);
    CHECK(r.out(1) == Outcome::OnTime && r.out(2) == Outcome::OnTime);
}

TEST(equal_time_finish_then_arrival_then_dispatch) {
    auto s = tiny();
    s->queueCapacity = 1;
    // Worker frees at 100; arrivals at 100 see the freed capacity in the same tick.
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(50, 0, 5000, 10), A(100, 0, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    // At 100: finish(0) -> arrival(2) finds queue full (job 1 still queued) -> shed.
    CHECK(r.out(2) == Outcome::ShedIncoming);
    CHECK(r.end(1) == 200);
}

TEST(surgeq_evicts_lower_ranked_resident) {
    auto s = tiny();
    s->queueCapacity = 1;
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 5000, 1), A(2, 0, 5000, 100)};
    Run sq(*s, v, Policy::SurgeQ), fifo(*s, v, Policy::Fifo);
    REQUIRE(sq.ok && fifo.ok);
    CHECK(sq.out(1) == Outcome::ShedResident && sq.end(1) == 2);
    CHECK(sq.out(2) == Outcome::OnTime);
    CHECK(fifo.out(2) == Outcome::ShedIncoming && fifo.out(1) == Outcome::OnTime);
    // A lower-value arrival does not evict.
    std::vector<Arrival> w = {A(0, 0, 5000, 10), A(1, 0, 5000, 100), A(2, 0, 5000, 1)};
    Run sq2(*s, w, Policy::SurgeQ);
    REQUIRE(sq2.ok);
    CHECK(sq2.out(2) == Outcome::ShedIncoming && sq2.out(1) == Outcome::OnTime);
    // Selection-only mode never evicts.
    s->params.fullMode = 0;
    Run sel(*s, v, Policy::SurgeQ);
    REQUIRE(sel.ok);
    CHECK(sel.out(2) == Outcome::ShedIncoming);
}

TEST(protected_jobs_wait_in_pending_then_drain) {
    auto s = tiny(2);
    s->queueCapacity = 1;
    s->pendingCapacity = 1;
    s->classes[1].flags = kProtected;
    s->params.shedding = 0;
    // Queue: job1 (class0) fills it. Protected job2 parks in pending, job3 (protected) is rejected.
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 5000, 10), A(2, 1, 5000, 10), A(3, 1, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(3) == Outcome::RejectedProducer);
    CHECK(r.out(2) == Outcome::OnTime && r.end(2) == 300);  // drained when job1 dispatched at 100
}

TEST(protected_arrival_evicts_any_unprotected_in_full_mode) {
    auto s = tiny(2);
    s->queueCapacity = 1;
    s->classes[1].flags = kProtected;
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 5000, 1000), A(2, 1, 5000, 1)};
    Run r(*s, v, Policy::SurgeQ);
    REQUIRE(r.ok);
    CHECK(r.out(1) == Outcome::ShedResident && r.out(2) == Outcome::OnTime);
}

TEST(pending_timeout) {
    auto s = tiny(2);
    s->queueCapacity = 1;
    s->pendingMaxWaitMs = 50;
    s->classes[1].flags = kProtected;
    s->params.shedding = 0;
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 5000, 10), A(2, 1, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(2) == Outcome::ProducerTimeout && r.end(2) == 52);
}

TEST(coalescing_replaces_queued_job) {
    auto s = tiny();
    s->classes[0].flags = kCoalescible;
    s->classes[0].coalesceKeys = 4;
    std::vector<Arrival> v = {A(0, 0, 5000, 10, 100, 9), A(10, 0, 5000, 10, 100, 1), A(20, 0, 5000, 10, 100, 1),
                              A(30, 0, 5000, 10, 100, 2)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(1) == Outcome::Coalesced && r.end(1) == 20);
    CHECK(r.out(2) == Outcome::OnTime && r.out(3) == Outcome::OnTime);
    CHECK(r.out(0) == Outcome::OnTime);  // running jobs are never coalesced
}

TEST(duplicates_are_dropped_and_excluded_from_value) {
    auto s = tiny();
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(10, 0, 5000, 10, 100, 0, 0)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(1) == Outcome::Duplicate);
    const Summary sum = r.sim.summary();
    CHECK(sum.eligibleOfferedValue == 10u && sum.valueDeliveredPpm == 1000000u);  // D5
}

TEST(retry_then_dead_letter) {
    auto s = tiny();
    s->classes[0].failurePpm = 1000000;  // every attempt fails
    s->classes[0].maxRetries = 2;
    std::vector<Arrival> v = {A(0, 0, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(0) == Outcome::DeadLetter && r.sim.attempts_of(0) == 3u);
    CHECK(r.sim.metrics().total.attemptsStarted == 3u && r.sim.metrics().total.offered == 1u);
    // No room before the deadline: straight to the dead-letter queue.
    std::vector<Arrival> w = {A(0, 0, 120, 10)};
    Run r2(*s, w, Policy::Fifo);
    REQUIRE(r2.ok);
    CHECK(r2.out(0) == Outcome::DeadLetter && r2.sim.attempts_of(0) == 1u);
}

TEST(urgent_promotion_beats_higher_density) {
    auto s = tiny(2);
    s->classes[0].flags = kCritical;
    s->params.urgencyWindowMs = 100;
    // Job 1 (critical, value 1) has slack: promoteAt = 400 - 100 - 100 = 200.
    // Job 2 (value 1000) has much higher density. At t=100, job 1 not yet
    // urgent -> job 2 goes first; with a tighter deadline job 1 is urgent.
    std::vector<Arrival> v = {A(0, 1, 5000, 10), A(10, 0, 400, 1), A(20, 1, 5000, 1000)};
    Run a(*s, v, Policy::SurgeQ);
    REQUIRE(a.ok);
    CHECK(a.end(2) == 200 && a.end(1) == 300 && a.out(1) == Outcome::OnTime);
    std::vector<Arrival> w = {A(0, 1, 5000, 10), A(10, 0, 250, 1), A(20, 1, 5000, 1000)};
    Run b(*s, w, Policy::SurgeQ);
    REQUIRE(b.ok);
    CHECK(b.end(1) == 200 && b.end(2) == 300);
    CHECK(b.sim.metrics().promotions == 1u);
}

TEST(predicted_expiry) {
    auto s = tiny();
    s->params.predictedExpiry = 1;
    // Job 1: deadline 150, estimate 100 -> LST 50; it cannot start before 100.
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(1, 0, 150, 10)};
    Run r(*s, v, Policy::SurgeQ);
    REQUIRE(r.ok);
    CHECK(r.out(1) == Outcome::ExpiredPredicted && r.end(1) == 51);
}

TEST(capacity_outage_drains) {
    auto s = tiny();
    s->workers = 2;
    s->capacityEventCount = 2;
    s->capacityEvents[0] = CapacityEvent{50, 0};
    s->capacityEvents[1] = CapacityEvent{500, 2};
    std::vector<Arrival> v = {A(0, 0, 5000, 10), A(60, 0, 5000, 10)};
    Run r(*s, v, Policy::Fifo);
    REQUIRE(r.ok);
    CHECK(r.out(0) == Outcome::OnTime && r.end(0) == 100);  // assigned work finishes
    CHECK(r.end(1) == 600);                                  // waits for recovery
}

// ---------------------------------------------------------------- properties

TEST(presets_conserve_and_are_deterministic_100_seeds) {
    for (std::uint32_t p = 0; p < kPresetCount; ++p) {
        for (std::uint64_t seed = 1; seed <= 100; ++seed) {
            auto s = std::make_unique<Scenario>();
            load_preset(static_cast<PresetId>(p), s.get());
            s->seed = seed;
            s->horizonMs = 20000;
            Trace t;
            REQUIRE(t.generate(*s, kMaxArrivals) == Status::Ok);
            for (std::uint32_t pol = 0; pol < kPolicyCount; ++pol) {
                sqtest::set_context("preset=" + std::to_string(p) + " seed=" + std::to_string(seed) + " policy=" +
                                    std::to_string(pol));
                auto a = std::make_unique<Simulator>();
                REQUIRE(a->init(*s, &t, static_cast<Policy>(pol)) == Status::Ok);
                REQUIRE(a->run_to_end() == Status::Ok);
                REQUIRE(a->check_conservation());
                if (seed <= 10) {  // chunked stepping must give the identical run
                    auto b = std::make_unique<Simulator>();
                    REQUIRE(b->init(*s, &t, static_cast<Policy>(pol)) == Status::Ok);
                    for (std::int64_t x = 0; x <= s->horizonMs; x += 37 + static_cast<std::int64_t>(seed)) REQUIRE(b->step_to(x) == Status::Ok);
                    REQUIRE(b->run_to_end() == Status::Ok);
                    REQUIRE(a->result_hash() == b->result_hash());
                }
            }
        }
    }
}

TEST(trace_generator_rate_matches_expectation) {
    // 100 seeds of a 60 s, 50/s single class: mean count ~3000 with Poisson-like spread.
    auto s = tiny();
    s->horizonMs = 60000;
    s->classes[0].ratePerSecMilli = 50000;
    double sum = 0, sumSq = 0;
    for (std::uint64_t seed = 1; seed <= 100; ++seed) {
        s->seed = seed;
        Trace t;
        REQUIRE(t.generate(*s, kMaxArrivals) == Status::Ok);
        const double n = t.size();
        sum += n;
        sumSq += n * n;
        for (std::uint32_t i = 1; i < t.size(); ++i) REQUIRE(t.at(i - 1).time <= t.at(i).time && t.at(i).id == i);
    }
    const double mean = sum / 100, var = sumSq / 100 - mean * mean;
    CHECK(mean > 2950 && mean < 3050);
    CHECK(var > 3000 * 0.7 && var < 3000 * 1.3);  // binomial with p<=0.05 ~ Poisson: var ~ mean
    CHECK(expected_arrivals(*s) == 3000u);
}

TEST(trace_is_reproducible_and_seed_sensitive) {
    Scenario s;
    load_preset(PresetId::AlertStorm, &s);
    Trace a, b, c;
    REQUIRE(a.generate(s, kMaxArrivals) == Status::Ok && b.generate(s, kMaxArrivals) == Status::Ok);
    CHECK(a.hash() == b.hash() && a.size() == b.size());
    s.seed = 43;
    REQUIRE(c.generate(s, kMaxArrivals) == Status::Ok);
    CHECK(c.hash() != a.hash());
    // Duplicates point at an earlier original of the same class.
    for (std::uint32_t i = 0; i < a.size(); ++i) {
        const Arrival& x = a.at(i);
        if (x.dedupeId != x.id) {
            REQUIRE(x.dedupeId < x.id && a.at(x.dedupeId).cls == x.cls && a.at(x.dedupeId).dedupeId == x.dedupeId);
        }
    }
}

TEST(validation_errors_name_the_field) {
    Scenario s;
    load_preset(PresetId::Dispatch, &s);
    ValidationError e{};
    CHECK(validate(s, &e) == Status::Ok);
    s.classes[1].serviceMaxMs = 1;
    CHECK(validate(s, &e) == Status::InvalidArgument && std::string(e.field) == "classes.serviceMaxMs" && e.index == 1);
    load_preset(PresetId::Dispatch, &s);
    s.queueCapacity = 9000;
    CHECK(validate(s, &e) == Status::InvalidArgument && std::string(e.field) == "queueCapacity");
    s.interactive = 0;
    CHECK(validate(s, &e) == Status::Ok);
}

TEST_MAIN()
