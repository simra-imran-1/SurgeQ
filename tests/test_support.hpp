// Tiny test harness (tests may use the STL; the engine may not).
// CHECK prints file:line, the expression, and the current context (seed and
// operation number) so a failing random test can be replayed exactly.
#ifndef SURGEQ_TEST_SUPPORT_HPP
#define SURGEQ_TEST_SUPPORT_HPP

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace sqtest {

struct Registry {
    std::vector<std::pair<std::string, std::function<void()>>> tests;
    int failures = 0;
    std::string context;
    static Registry& get() {
        static Registry r;
        return r;
    }
};

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { Registry::get().tests.emplace_back(name, std::move(fn)); }
};

inline void set_context(const std::string& c) { Registry::get().context = c; }

inline bool report(bool ok, const char* expr, const char* file, int line) {
    if (!ok) {
        auto& r = Registry::get();
        ++r.failures;
        std::fprintf(stderr, "  FAIL %s:%d: %s  [%s]\n", file, line, expr, r.context.c_str());
    }
    return ok;
}

inline int run_all() {
    auto& r = Registry::get();
    for (auto& t : r.tests) {
        const int before = r.failures;
        r.context.clear();
        t.second();
        std::printf("%s %s\n", r.failures == before ? "[ ok ]" : "[FAIL]", t.first.c_str());
        if (r.failures - before > 20) break;  // don't flood the console
    }
    std::printf("%zu tests, %d failed checks\n", r.tests.size(), r.failures);
    return r.failures == 0 ? 0 : 1;
}

}  // namespace sqtest

#define SQ_CONCAT2(a, b) a##b
#define SQ_CONCAT(a, b) SQ_CONCAT2(a, b)
#define TEST(name)                                                              \
    static void name();                                                         \
    static ::sqtest::Registrar SQ_CONCAT(reg_, name)(#name, &name);             \
    static void name()

// CHECK keeps going; REQUIRE returns from the test on failure.
#define CHECK(expr) ::sqtest::report(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define REQUIRE(expr)                                                     \
    do {                                                                  \
        if (!::sqtest::report(static_cast<bool>(expr), #expr, __FILE__, __LINE__)) return; \
    } while (0)

#define TEST_MAIN() \
    int main() { return ::sqtest::run_all(); }

#endif  // SURGEQ_TEST_SUPPORT_HPP
