// The C ABI as the browser Worker uses it: handles, field setters, frames.
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "surgeq/c_api.h"
#include "surgeq/sim/scenario.hpp"
#include "surgeq/sim/simulator.hpp"
#include "surgeq/sim/trace.hpp"
#include "test_support.hpp"

TEST(scenario_set_get_roundtrip_and_validation) {
    const int32_t h = sq_scenario_new(0);
    REQUIRE(h > 0);
    uint32_t lo = 0, hi = 0;
    CHECK(sq_scenario_get(h, SQF_WORKERS, 0, &lo, &hi) == SQ_OK && lo == 4u);
    CHECK(sq_scenario_set(h, SQF_SEED, 0, 0xDEADBEEFu, 0x12u) == SQ_OK);
    CHECK(sq_scenario_get(h, SQF_SEED, 0, &lo, &hi) == SQ_OK && lo == 0xDEADBEEFu && hi == 0x12u);
    CHECK(sq_scenario_set(h, SQF_CLASS_VALUE, 2, 77, 0) == SQ_OK);
    CHECK(sq_scenario_get(h, SQF_CLASS_VALUE, 2, &lo, &hi) == SQ_OK && lo == 77u);
    CHECK(sq_scenario_set(h, SQF_FULL_MODE, 0, 300, 0) == SQ_INVALID_ARGUMENT);  // byte field
    CHECK(sq_scenario_set(h, SQF_CLASS_VALUE, 16, 1, 0) == SQ_INVALID_ARGUMENT);  // bad index
    CHECK(sq_scenario_set(h, 999, 0, 1, 0) == SQ_INVALID_ARGUMENT);
    CHECK(sq_scenario_validate(h) == SQ_OK);
    CHECK(sq_scenario_set(h, SQF_CLASS_SERVICE_MIN_MS, 1, 0, 0) == SQ_OK);
    CHECK(sq_scenario_validate(h) == SQ_INVALID_CONFIG);
    CHECK(std::string(sq_last_error_field()) == "classes.serviceMinMs" && sq_last_error_index() == 1);
    const char* nm = "Ambulance";
    CHECK(sq_scenario_set_name(h, 0, nm, 9) == SQ_OK && std::string(sq_scenario_get_name(h, 0)) == "Ambulance");
    CHECK(sq_scenario_set_name(h, 0, nm, 40) == SQ_INVALID_ARGUMENT);
    CHECK(sq_scenario_destroy(h) == SQ_OK && sq_scenario_destroy(h) == SQ_BAD_HANDLE);
    CHECK(sq_scenario_new(9) < 0);
}

TEST(run_matches_direct_simulator_and_frames_are_well_formed) {
    const int32_t sc = sq_scenario_new(0);
    REQUIRE(sc > 0);
    const uint32_t pols[2] = {0, 4};
    const int32_t run = sq_run_new(sc, pols, 2);
    REQUIRE(run > 0);
    CHECK(sq_run_horizon(run) == 60000u && sq_run_trace_size(run) > 1000u);
    CHECK(sq_run_now(run) == 0u);  // not the 0xFFFFFFFF sentinel before the first step
    std::vector<uint32_t> frame(8192);
    for (uint32_t t = 0; t <= 60000; t += 2500) {
        REQUIRE(sq_run_step_to(run, t) == SQ_OK);
        for (uint32_t lane = 0; lane < 2; ++lane) {
            const int32_t n = sq_run_frame(run, lane, frame.data(), 8192);
            REQUIRE(n > 48);
            REQUIRE(frame[0] == 0x53514652u && frame[1] == 1u && frame[2] == t);
            REQUIRE(frame[4] == (lane == 0 ? 0u : 4u));
        }
    }
    CHECK(sq_run_frame(run, 0, frame.data(), 10) == -SQ_BUFFER_TOO_SMALL);
    CHECK(sq_run_frame(run, 2, frame.data(), 8192) == -SQ_INVALID_ARGUMENT);
    // Same result as the C++ API directly.
    surgeq::sim::Scenario s;
    surgeq::sim::load_preset(surgeq::sim::PresetId::Dispatch, &s);
    auto trace = std::make_unique<surgeq::sim::Trace>();
    REQUIRE(trace->generate(s, surgeq::sim::kMaxArrivals) == surgeq::Status::Ok);
    auto direct = std::make_unique<surgeq::sim::Simulator>();
    REQUIRE(direct->init(s, trace.get(), surgeq::sim::Policy::SurgeQ) == surgeq::Status::Ok);
    REQUIRE(direct->run_to_end() == surgeq::Status::Ok);
    uint32_t lo = 0, hi = 0;
    REQUIRE(sq_run_result_hash(run, 1, &lo, &hi) == SQ_OK);
    CHECK(((static_cast<uint64_t>(hi) << 32) | lo) == direct->result_hash());
    // Series: one point per 100 ms.
    std::vector<uint32_t> pts(8 * 700);
    CHECK(sq_run_series(run, 0, 0, pts.data(), 700) == 601);
    CHECK(pts[8 * 600] == 60000u);
    // Inspector record.
    uint32_t job[12];
    CHECK(sq_run_job(run, 1, 0, job, 12) == 12);
    CHECK(job[7] != 0u);  // first job has an outcome by the end
    CHECK(sq_run_job(run, 1, 999999, job, 12) == -SQ_INVALID_ARGUMENT);
    CHECK(sq_run_destroy(run) == SQ_OK && sq_run_step_to(run, 1) == SQ_BAD_HANDLE);
    CHECK(sq_scenario_destroy(sc) == SQ_OK);
}

TEST(run_rejects_invalid_scenarios_and_lane_counts) {
    const int32_t sc = sq_scenario_new(1);
    const uint32_t pols[5] = {0, 1, 2, 3, 4};
    CHECK(sq_run_new(sc, pols, 5) == -SQ_INVALID_ARGUMENT);
    CHECK(sq_run_new(sc, pols, 0) == -SQ_INVALID_ARGUMENT);
    const uint32_t bad[1] = {7};
    CHECK(sq_run_new(sc, bad, 1) == -SQ_INVALID_ARGUMENT);
    CHECK(sq_scenario_set(sc, SQF_WORKERS, 0, 0, 0) == SQ_OK);
    CHECK(sq_run_new(sc, pols, 2) == -SQ_INVALID_CONFIG);
    CHECK(sq_run_new(123, pols, 2) == -SQ_BAD_HANDLE);
    sq_scenario_destroy(sc);
}

TEST_MAIN()
