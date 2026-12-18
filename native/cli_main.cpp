// surgeq_cli: native command-line driver. STL is allowed here (not in engine/).
//
//   surgeq_cli version
//   surgeq_cli hello [--seed N] [--n N] [--expect HEX16]
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "surgeq/c_api.h"
#include "surgeq/config.hpp"
#include "surgeq/hash.hpp"
#include "surgeq/hello.hpp"

namespace {

int usage() {
    std::cerr << "usage:\n"
                 "  surgeq_cli version\n"
                 "  surgeq_cli hello [--seed N] [--n N] [--expect HEX16]\n";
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
            if (!parse_u64(v, n) || n == 0 || n > surgeq::kHelloMaxOps) {
                std::cerr << "--n must be 1.." << surgeq::kHelloMaxOps << "\n";
                return 2;
            }
        } else if (a == "--expect") {
            expect = v;
        } else {
            return usage();
        }
    }
    std::uint64_t h = 0;
    if (surgeq::hello_hash(seed, static_cast<std::uint32_t>(n), &h) != surgeq::Status::Ok) {
        std::cerr << "hello_hash failed\n";
        return 1;
    }
    char hex[17];
    surgeq::to_hex16(h, hex);
    std::cout << "surgeq hello seed=" << seed << " n=" << n << " hash=" << hex << "\n";
    if (!expect.empty() && expect != hex) {
        std::cerr << "MISMATCH: expected " << expect << "\n";
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string cmd = argv[1];
    if (cmd == "version") {
        std::cout << "surgeq engine " << surgeq::kEngineVersionMajor << "." << surgeq::kEngineVersionMinor << "."
                  << surgeq::kEngineVersionPatch << " abi " << sq_abi_version() <<
#if defined(__EMSCRIPTEN__)
            " (wasm)"
#else
            " (native)"
#endif
                  << "\n";
        return 0;
    }
    if (cmd == "hello") return cmd_hello(argc, argv);
    return usage();
}
