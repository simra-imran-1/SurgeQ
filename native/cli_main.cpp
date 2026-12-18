// surgeq_cli: native command-line driver. STL is allowed here (not in engine/).
//
//   surgeq_cli version
//   surgeq_cli hello [--seed N] [--n N] [--expect HEX16]
//   surgeq_cli run [--preset dispatch|checkout|alerts] [--policy all|fifo|priority|edf|density|surgeq]
//                  [--seed N] [--horizon MS] [--load PERMILLE] [--selection-only] [--csv] [--native-limits]
//   surgeq_cli stress [--arrivals N]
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
                 "  surgeq_cli stress [--arrivals N] [--policy NAME]\n";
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
    return usage();
}
