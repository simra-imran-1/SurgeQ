// surgeq_cli: native command-line driver. STL is allowed here (not in engine/).
//
//   surgeq_cli version
//   surgeq_cli hello [--seed N] [--n N] [--expect HEX16]
//   surgeq_cli run [--preset dispatch|checkout|alerts] [--policy all|fifo|priority|edf|density|surgeq]
//                  [--seed N] [--horizon MS] [--load PERMILLE] [--selection-only] [--csv] [--native-limits]
//   surgeq_cli stress [--arrivals N]
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "surgeq/c_api.h"
#include "surgeq/config.hpp"
#include "surgeq/hash.hpp"
#include "surgeq/hello.hpp"
#include "surgeq/sim/scenario.hpp"
#include "surgeq/sim/simulator.hpp"
#include "surgeq/sim/trace.hpp"

using namespace surgeq;

namespace {

int usage() {
    std::cerr << "usage:\n"
                 "  surgeq_cli version\n"
                 "  surgeq_cli hello [--seed N] [--n N] [--expect HEX16]\n"
                 "  surgeq_cli run [--preset dispatch|checkout|alerts] [--policy all|fifo|priority|edf|density|surgeq]\n"
                 "                 [--seed N] [--horizon MS] [--load PERMILLE] [--alpha N] [--selection-only]\n"
                 "                 [--csv] [--classes] [--native-limits]\n"
                 "  surgeq_cli stress [--arrivals N] [--policy NAME]\n"
                 "  surgeq_cli experiment [--seeds N] [--horizon MS]   (markdown report to stdout)\n";
    return 2;
}

bool parse_u64(const std::string& s, std::uint64_t& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 0);
    if (end == nullptr || *end != '\0') return false;
    out = static_cast<std::uint64_t>(v);
    return true;
}

std::string hex(std::uint64_t v) {
    char b[17];
    to_hex16(v, b);
    return b;
}

std::string pct(std::uint64_t ppm) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f%%", static_cast<double>(ppm) / 10000.0);
    return b;
}

int cmd_hello(int argc, char** argv) {
    std::uint64_t seed = 42;
    std::uint64_t n = 50000;
    std::string expect;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (i + 1 >= argc) return usage();
        const std::string v = argv[++i];
        if (a == "--seed") {
            if (!parse_u64(v, seed)) return usage();
        } else if (a == "--n") {
            if (!parse_u64(v, n) || n == 0 || n > kHelloMaxOps) {
                std::cerr << "--n must be 1.." << kHelloMaxOps << "\n";
                return 2;
            }
        } else if (a == "--expect") {
            expect = v;
        } else {
            return usage();
        }
    }
    std::uint64_t h = 0;
    if (hello_hash(seed, static_cast<std::uint32_t>(n), &h) != Status::Ok) {
        std::cerr << "hello_hash failed\n";
        return 1;
    }
    std::cout << "surgeq hello seed=" << seed << " n=" << n << " hash=" << hex(h) << "\n";
    if (!expect.empty() && expect != hex(h)) {
        std::cerr << "MISMATCH: expected " << expect << "\n";
        return 1;
    }
    return 0;
}

bool parse_policy(const std::string& s, std::vector<sim::Policy>& out) {
    const struct {
        const char* name;
        sim::Policy p;
    } table[] = {{"fifo", sim::Policy::Fifo}, {"priority", sim::Policy::Priority}, {"edf", sim::Policy::Edf},
                 {"density", sim::Policy::Density}, {"surgeq", sim::Policy::SurgeQ}};
    out.clear();
    for (const auto& e : table) {
        if (s == "all" || s == e.name) out.push_back(e.p);
    }
    return !out.empty();
}

bool parse_preset(const std::string& s, sim::PresetId& out) {
    if (s == "dispatch") out = sim::PresetId::Dispatch;
    else if (s == "checkout") out = sim::PresetId::Checkout;
    else if (s == "alerts") out = sim::PresetId::AlertStorm;
    else return false;
    return true;
}

void print_classes(const sim::Scenario& sc, const sim::Simulator& s) {
    const sim::Metrics& m = s.metrics();
    std::printf("    %-20s %8s %8s %8s %8s %8s %8s %8s\n", "class", "offered", "on-time", "late", "shed", "expired", "other", "inflight");
    for (std::uint32_t c = 0; c < sc.classCount; ++c) {
        const sim::ClassMetrics& k = m.perClass[c];
        auto o = [&](sim::Outcome x) { return static_cast<unsigned long long>(k.outcomes[static_cast<int>(x)]); };
        const unsigned long long shed = o(sim::Outcome::ShedIncoming) + o(sim::Outcome::ShedResident);
        const unsigned long long expired = o(sim::Outcome::ExpiredActual) + o(sim::Outcome::ExpiredPredicted);
        unsigned long long inflight = 0;
        for (int i = 1; i <= 4; ++i) inflight += k.inFlight[i];
        const unsigned long long other = k.offered - o(sim::Outcome::OnTime) - o(sim::Outcome::Late) - shed - expired - inflight;
        std::printf("    %-20s %8llu %8llu %8llu %8llu %8llu %8llu %8llu\n", sc.classes[c].name,
                    static_cast<unsigned long long>(k.offered), o(sim::Outcome::OnTime), o(sim::Outcome::Late), shed, expired,
                    other, inflight);
    }
}

int cmd_run(int argc, char** argv, bool stress) {
    sim::PresetId preset = sim::PresetId::Dispatch;
    std::vector<sim::Policy> policies;
    parse_policy("all", policies);
    std::uint64_t seed = 42, horizon = 0, load = 1000, alpha = 0, arrivals = 1000000;
    bool alphaSet = false, selectionOnly = false, csv = false, classes = false, nativeLimits = stress;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--selection-only") { selectionOnly = true; continue; }
        if (a == "--csv") { csv = true; continue; }
        if (a == "--classes") { classes = true; continue; }
        if (a == "--native-limits") { nativeLimits = true; continue; }
        if (i + 1 >= argc) return usage();
        const std::string v = argv[++i];
        if (a == "--preset") { if (!parse_preset(v, preset)) return usage(); }
        else if (a == "--policy") { if (!parse_policy(v, policies)) return usage(); }
        else if (a == "--seed") { if (!parse_u64(v, seed)) return usage(); }
        else if (a == "--horizon") { if (!parse_u64(v, horizon)) return usage(); }
        else if (a == "--load") { if (!parse_u64(v, load)) return usage(); }
        else if (a == "--alpha") { if (!parse_u64(v, alpha)) return usage(); alphaSet = true; }
        else if (a == "--arrivals") { if (!parse_u64(v, arrivals)) return usage(); }
        else return usage();
    }
    auto sc = std::make_unique<sim::Scenario>();
    sim::load_preset(preset, sc.get());
    sc->seed = seed;
    if (horizon) sc->horizonMs = static_cast<std::int64_t>(horizon);
    if (nativeLimits) sc->interactive = 0;
    if (alphaSet) sc->params.alpha = static_cast<std::uint32_t>(alpha);
    if (selectionOnly) sc->params.fullMode = 0;
    for (std::uint32_t c = 0; c < sc->classCount; ++c)
        sc->classes[c].ratePerSecMilli = static_cast<std::uint32_t>(sc->classes[c].ratePerSecMilli * load / 1000u);
    if (stress) {
        // Ten simulated minutes, all rates scaled so the expected count hits the target.
        sc->phaseCount = 0;
        sc->capacityEventCount = 0;
        sc->queueCapacity = 50000;
        sc->horizonMs = 600000;
        const std::uint64_t base = sim::expected_arrivals(*sc);
        const std::uint64_t factor = base == 0 ? 1 : (arrivals * 1000u + base / 2u) / base;  // permille
        std::uint32_t total = 0;
        for (std::uint32_t c = 0; c < sc->classCount; ++c) {
            sc->classes[c].ratePerSecMilli = static_cast<std::uint32_t>(sc->classes[c].ratePerSecMilli * factor / 1000u);
            total += sc->classes[c].ratePerSecMilli;
        }
        // Scale workers too so the system runs near (not far beyond) capacity.
        std::uint64_t workMilli = 0;
        for (std::uint32_t c = 0; c < sc->classCount; ++c)
            workMilli += static_cast<std::uint64_t>(sc->classes[c].ratePerSecMilli) * (sc->classes[c].serviceMinMs + sc->classes[c].serviceMaxMs) / 2u;
        const std::uint64_t needed = workMilli / 1000000u + 1u;  // worker-seconds per second
        sc->workers = static_cast<std::uint32_t>(needed > sim::kMaxWorkers ? sim::kMaxWorkers : needed);
        (void)total;
    }
    sim::ValidationError err{};
    if (sim::validate(*sc, &err) != Status::Ok) {
        std::cerr << "invalid scenario: " << err.field;
        if (err.index >= 0) std::cerr << "[" << err.index << "]";
        std::cerr << ": " << err.message << "\n";
        return 2;
    }
    auto trace = std::make_unique<sim::Trace>();
    const auto t0 = std::chrono::steady_clock::now();
    if (trace->generate(*sc, sim::kMaxArrivals) != Status::Ok) {
        std::cerr << "trace generation failed\n";
        return 1;
    }
    const double genMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (csv) {
        std::cout << "preset,policy,seed,load_permille,arrivals,trace_hash,value_delivered_ppm,deadline_hit_ppm,on_time_value,"
                     "eligible_value,utilization_ppm,p50_ms,p95_ms,p99_ms,shed,expired,dead_letter,result_hash\n";
    } else {
        std::cout << sim::preset_name(preset) << "  seed=" << seed << "  horizon=" << sc->horizonMs << "ms  load=x"
                  << static_cast<double>(load) / 1000.0 << "  mode=" << (sc->params.fullMode ? "full" : "selection-only")
                  << "\narrivals=" << trace->size() << "  trace_hash=" << hex(trace->hash()) << "  (generated in " << genMs
                  << " ms)\n\n";
        std::printf("  %-9s %9s %9s %7s %7s %7s %7s %7s %7s  %s\n", "policy", "value", "hit", "util", "p50", "p95", "p99", "shed",
                    "expired", "result_hash");
    }
    for (sim::Policy p : policies) {
        auto s = std::make_unique<sim::Simulator>();
        if (s->init(*sc, trace.get(), p) != Status::Ok) {
            std::cerr << "init failed\n";
            return 1;
        }
        const auto r0 = std::chrono::steady_clock::now();
        (void)s->run_to_end();
        const double runMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - r0).count();
        if (!s->check_conservation()) {
            std::cerr << "CONSERVATION FAILED for " << sim::policy_name(p) << "\n";
            return 1;
        }
        const sim::Summary sum = s->summary();
        const sim::ClassMetrics& m = s->metrics().total;
        auto o = [&](sim::Outcome x) { return static_cast<unsigned long long>(m.outcomes[static_cast<int>(x)]); };
        const unsigned long long shed = o(sim::Outcome::ShedIncoming) + o(sim::Outcome::ShedResident);
        const unsigned long long expired = o(sim::Outcome::ExpiredActual) + o(sim::Outcome::ExpiredPredicted);
        if (csv) {
            std::cout << sim::preset_name(preset) << "," << sim::policy_name(p) << "," << seed << "," << load << "," << trace->size()
                      << "," << hex(trace->hash()) << "," << sum.valueDeliveredPpm << "," << sum.deadlineHitPpm << ","
                      << sum.onTimeValue << "," << sum.eligibleOfferedValue << "," << sum.utilizationPpm << "," << sum.latencyP50
                      << "," << sum.latencyP95 << "," << sum.latencyP99 << "," << shed << "," << expired << ","
                      << o(sim::Outcome::DeadLetter) << "," << hex(s->result_hash()) << "\n";
        } else {
            std::printf("  %-9s %9s %9s %7s %7llu %7llu %7llu %7llu %7llu  %s%s\n", sim::policy_name(p),
                        pct(sum.valueDeliveredPpm).c_str(), pct(sum.deadlineHitPpm).c_str(), pct(sum.utilizationPpm).c_str(),
                        static_cast<unsigned long long>(sum.latencyP50), static_cast<unsigned long long>(sum.latencyP95),
                        static_cast<unsigned long long>(sum.latencyP99), shed, expired, hex(s->result_hash()).c_str(),
                        stress ? ("  (" + std::to_string(runMs) + " ms)").c_str() : "");
            if (classes) print_classes(*sc, *s);
        }
    }
    if (!csv) std::cout << "\nvalue = on-time value / offered value excluding duplicates and coalesced (D5). Latency ms, approx.\n";
    return 0;
}

// ---------------------------------------------------------------- experiments

struct Variant {
    const char* name;
    sim::Policy policy;
    int fullMode, shedding, predicted, alpha, urgency;  // -1 = preset default
    int expireProtected = -1;
};

double run_value(const sim::Scenario& base, const sim::Trace& trace, const Variant& v) {
    sim::Scenario sc = base;
    if (v.fullMode >= 0) sc.params.fullMode = static_cast<std::uint8_t>(v.fullMode);
    if (v.shedding >= 0) sc.params.shedding = static_cast<std::uint8_t>(v.shedding);
    if (v.predicted >= 0) sc.params.predictedExpiry = static_cast<std::uint8_t>(v.predicted);
    if (v.alpha >= 0) sc.params.alpha = static_cast<std::uint32_t>(v.alpha);
    if (v.urgency >= 0) sc.params.urgencyWindowMs = static_cast<std::uint32_t>(v.urgency);
    if (v.expireProtected >= 0) sc.params.expireProtected = static_cast<std::uint8_t>(v.expireProtected);
    auto s = std::make_unique<sim::Simulator>();
    if (s->init(sc, &trace, v.policy) != Status::Ok) return -1;
    (void)s->run_to_end();
    if (!s->check_conservation()) {
        std::cerr << "conservation failed\n";
        std::exit(1);
    }
    return static_cast<double>(s->summary().valueDeliveredPpm) / 10000.0;
}

double quantile(std::vector<double> v, double q) {
    std::sort(v.begin(), v.end());
    const double pos = q * static_cast<double>(v.size() - 1);
    const std::size_t i = static_cast<std::size_t>(pos);
    const double frac = pos - static_cast<double>(i);
    return i + 1 < v.size() ? v[i] * (1 - frac) + v[i + 1] * frac : v[i];
}

int cmd_experiment(int argc, char** argv) {
    std::uint64_t seeds = 30, horizon = 60000;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--seeds") { if (!parse_u64(v, seeds) || seeds == 0) return usage(); }
        else if (a == "--horizon") { if (!parse_u64(v, horizon)) return usage(); }
        else return usage();
    }
    const std::uint64_t loads[] = {700, 1000, 1500, 2000};
    const Variant pols[] = {{"FIFO", sim::Policy::Fifo, -1, -1, -1, -1, -1},
                            {"Priority", sim::Policy::Priority, -1, -1, -1, -1, -1},
                            {"EDF", sim::Policy::Edf, -1, -1, -1, -1, -1},
                            {"Density", sim::Policy::Density, -1, -1, -1, -1, -1},
                            {"SurgeQ", sim::Policy::SurgeQ, 1, -1, -1, -1, -1}};
    const Variant ablations[] = {{"SurgeQ selection-only", sim::Policy::SurgeQ, 0, -1, -1, -1, -1},
                                 {"SurgeQ - shedding", sim::Policy::SurgeQ, 1, 0, -1, -1, -1},
                                 {"SurgeQ - predicted expiry", sim::Policy::SurgeQ, 1, -1, 0, -1, -1},
                                 {"SurgeQ - aging (alpha 0)", sim::Policy::SurgeQ, 1, -1, -1, 0, -1},
                                 {"SurgeQ - urgency (window 0)", sim::Policy::SurgeQ, 1, -1, -1, -1, 0},
                                 {"SurgeQ - predicted expiry for protected", sim::Policy::SurgeQ, 1, -1, -1, -1, -1, 0}};
    std::cout << "# SurgeQ experiments\n\nGenerated by `surgeq_cli experiment --seeds " << seeds << " --horizon " << horizon
              << "`. Engine " << kEngineVersionMajor << "." << kEngineVersionMinor << "." << kEngineVersionPatch
              << ", trace generator v" << sim::kTraceGeneratorVersion << ".\n\n"
              << "Each cell: median **value delivered** over " << seeds
              << " seeds (on-time value / offered value excluding duplicates and coalesced). Every policy sees the identical "
                 "trace for a given seed (paired design). *Gap* = SurgeQ minus the best baseline for that row (chosen by median), "
                 "computed per seed, reported as median [IQR] in percentage points. Load = multiplier on all preset rates "
                 "(surges and outages included). Synthetic workloads: this shows policy behaviour on these scenarios, nothing "
                 "about production systems.\n";
    for (std::uint32_t p = 0; p < sim::kPresetCount; ++p) {
        std::cout << "\n## " << sim::preset_name(static_cast<sim::PresetId>(p)) << "\n\n";
        std::cout << "| Load | FIFO | Priority | EDF | Density | SurgeQ | best baseline | gap (pp) |\n|---|---|---|---|---|---|---|---|\n";
        std::vector<std::vector<double>> ablate(6);
        std::vector<double> ablateBase;
        for (std::uint64_t load : loads) {
            std::vector<std::vector<double>> vals(5);
            for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
                auto sc = std::make_unique<sim::Scenario>();
                sim::load_preset(static_cast<sim::PresetId>(p), sc.get());
                sc->seed = seed;
                sc->horizonMs = static_cast<std::int64_t>(horizon);
                for (std::uint32_t c = 0; c < sc->classCount; ++c)
                    sc->classes[c].ratePerSecMilli = static_cast<std::uint32_t>(sc->classes[c].ratePerSecMilli * load / 1000u);
                auto trace = std::make_unique<sim::Trace>();
                if (trace->generate(*sc, sim::kMaxArrivals) != Status::Ok) return 1;
                for (int k = 0; k < 5; ++k) vals[static_cast<std::size_t>(k)].push_back(run_value(*sc, *trace, pols[k]));
                if (load == 1500) {
                    ablateBase.push_back(vals[4].back());
                    for (int k = 0; k < 6; ++k) ablate[static_cast<std::size_t>(k)].push_back(run_value(*sc, *trace, ablations[k]));
                }
            }
            int best = 0;
            for (int k = 1; k < 4; ++k)
                if (quantile(vals[static_cast<std::size_t>(k)], 0.5) > quantile(vals[static_cast<std::size_t>(best)], 0.5)) best = k;
            std::vector<double> gap;
            for (std::size_t i = 0; i < vals[4].size(); ++i) gap.push_back(vals[4][i] - vals[static_cast<std::size_t>(best)][i]);
            char line[512];
            std::snprintf(line, sizeof line, "| x%.1f | %.1f%% | %.1f%% | %.1f%% | %.1f%% | **%.1f%%** | %s | %+.1f [%+.1f, %+.1f] |\n",
                          static_cast<double>(load) / 1000.0, quantile(vals[0], 0.5), quantile(vals[1], 0.5), quantile(vals[2], 0.5),
                          quantile(vals[3], 0.5), quantile(vals[4], 0.5), pols[best].name, quantile(gap, 0.5), quantile(gap, 0.25),
                          quantile(gap, 0.75));
            std::cout << line;
        }
        std::cout << "\nAblations at load x1.5 (paired vs full SurgeQ, median [IQR] pp; negative = the removed feature was helping):\n\n"
                  << "| Variant | median value | change vs full SurgeQ |\n|---|---|---|\n";
        for (int k = 0; k < 6; ++k) {
            std::vector<double> d;
            for (std::size_t i = 0; i < ablateBase.size(); ++i) d.push_back(ablate[static_cast<std::size_t>(k)][i] - ablateBase[i]);
            char line[256];
            std::snprintf(line, sizeof line, "| %s | %.1f%% | %+.1f [%+.1f, %+.1f] |\n", ablations[k].name,
                          quantile(ablate[static_cast<std::size_t>(k)], 0.5), quantile(d, 0.5), quantile(d, 0.25), quantile(d, 0.75));
            std::cout << line;
        }
    }
    // ---- estimate sensitivity and aging/starvation (dispatch preset, load x1.5)
    std::cout << "\n## Estimate sensitivity (dispatch, load x1.5)\n\nSchedulers only see estimates. Estimate error = uniform "
                 "+/- this percentage of the class mean. Median over seeds; predicted drops = jobs SurgeQ dropped as "
                 "\"expired (predicted)\".\n\n| Estimate error | Density value | SurgeQ value | SurgeQ late jobs | SurgeQ predicted drops |\n|---|---|---|---|---|\n";
    for (std::uint32_t err : {0u, 20u, 50u, 90u}) {
        std::vector<double> dv, sv, late, pred;
        for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
            auto sc = std::make_unique<sim::Scenario>();
            sim::load_preset(sim::PresetId::Dispatch, sc.get());
            sc->seed = seed;
            sc->horizonMs = static_cast<std::int64_t>(horizon);
            for (std::uint32_t c = 0; c < sc->classCount; ++c) {
                sc->classes[c].estErrorPct = err;
                sc->classes[c].ratePerSecMilli = sc->classes[c].ratePerSecMilli * 3u / 2u;
            }
            auto trace = std::make_unique<sim::Trace>();
            if (trace->generate(*sc, sim::kMaxArrivals) != Status::Ok) return 1;
            dv.push_back(run_value(*sc, *trace, pols[3]));
            auto s = std::make_unique<sim::Simulator>();
            (void)s->init(*sc, trace.get(), sim::Policy::SurgeQ);
            (void)s->run_to_end();
            sv.push_back(static_cast<double>(s->summary().valueDeliveredPpm) / 10000.0);
            late.push_back(static_cast<double>(s->metrics().total.outcomes[static_cast<int>(sim::Outcome::Late)]));
            pred.push_back(static_cast<double>(s->metrics().total.outcomes[static_cast<int>(sim::Outcome::ExpiredPredicted)]));
        }
        char line[256];
        std::snprintf(line, sizeof line, "| +/-%u%% | %.1f%% | %.1f%% | %.0f | %.0f |\n", err, quantile(dv, 0.5), quantile(sv, 0.5),
                      quantile(late, 0.5), quantile(pred, 0.5));
        std::cout << line;
    }
    std::cout << "\n## Aging and starvation (dispatch, load x1.5)\n\nalpha = how fast waiting raises a job's rank (density units per "
                 "ms; rho is scaled by 65,536). *Paperwork waited too long* = share of paperwork jobs that left the queue after "
                 "waiting more than half their deadline. Median over seeds.\n\n| alpha | SurgeQ value | paperwork on time | paperwork waited too long | max wait (ms) |\n|---|---|---|---|---|\n";
    for (std::uint32_t alpha : {0u, 4u, 64u, 1024u, 16384u}) {
        std::vector<double> v, onTime, tooLong, maxWait;
        for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
            auto sc = std::make_unique<sim::Scenario>();
            sim::load_preset(sim::PresetId::Dispatch, sc.get());
            sc->seed = seed;
            sc->horizonMs = static_cast<std::int64_t>(horizon);
            sc->params.alpha = alpha;
            for (std::uint32_t c = 0; c < sc->classCount; ++c) sc->classes[c].ratePerSecMilli = sc->classes[c].ratePerSecMilli * 3u / 2u;
            auto trace = std::make_unique<sim::Trace>();
            if (trace->generate(*sc, sim::kMaxArrivals) != Status::Ok) return 1;
            auto s = std::make_unique<sim::Simulator>();
            (void)s->init(*sc, trace.get(), sim::Policy::SurgeQ);
            (void)s->run_to_end();
            const sim::ClassMetrics& pw = s->metrics().perClass[2];
            v.push_back(static_cast<double>(s->summary().valueDeliveredPpm) / 10000.0);
            onTime.push_back(pw.offered ? 100.0 * static_cast<double>(pw.outcomes[static_cast<int>(sim::Outcome::OnTime)]) / static_cast<double>(pw.offered) : 0);
            tooLong.push_back(pw.offered ? 100.0 * static_cast<double>(pw.waitedTooLong) / static_cast<double>(pw.offered) : 0);
            maxWait.push_back(static_cast<double>(pw.maxWaitMs));
        }
        char line[256];
        std::snprintf(line, sizeof line, "| %u | %.1f%% | %.1f%% | %.1f%% | %.0f |\n", alpha, quantile(v, 0.5), quantile(onTime, 0.5),
                      quantile(tooLong, 0.5), quantile(maxWait, 0.5));
        std::cout << line;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    if (cmd == "version") {
        std::cout << "surgeq engine " << kEngineVersionMajor << "." << kEngineVersionMinor << "." << kEngineVersionPatch << " abi "
                  << sq_abi_version() << " trace-gen v" << sim::kTraceGeneratorVersion <<
#if defined(__EMSCRIPTEN__)
            " (wasm)"
#else
            " (native)"
#endif
                  << "\n";
        return 0;
    }
    if (cmd == "hello") return cmd_hello(argc, argv);
    if (cmd == "run") return cmd_run(argc, argv, false);
    if (cmd == "stress") return cmd_run(argc, argv, true);
    if (cmd == "experiment") return cmd_experiment(argc, argv);
    return usage();
}
