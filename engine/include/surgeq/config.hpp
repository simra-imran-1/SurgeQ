// SurgeQ engine: compile-time configuration and the small assert macro.
//
// Engine rule: only the audited scalar headers below may be included anywhere
// under engine/ (see scripts/audit_engine_includes.cmake):
//   <cstdint> <cstddef> <cstring> <type_traits> <limits> <new>
#ifndef SURGEQ_CONFIG_HPP
#define SURGEQ_CONFIG_HPP

#include <cstdint>

namespace surgeq {

// Bumped whenever an output that is hashed for parity changes meaning.
constexpr std::uint32_t kEngineVersionMajor = 0;
constexpr std::uint32_t kEngineVersionMinor = 1;
constexpr std::uint32_t kEngineVersionPatch = 0;

// Version of the C ABI exposed to the browser Worker and other embedders.
constexpr std::uint32_t kAbiVersion = 3;

}  // namespace surgeq

// SURGEQ_ASSERT checks an internal invariant. It is on in Debug builds and in
// tests (SURGEQ_ENABLE_ASSERTS) and compiles to nothing in Release. It traps
// rather than printing, because the engine has no I/O and no exceptions.
#if defined(SURGEQ_ENABLE_ASSERTS) || !defined(NDEBUG)
#define SURGEQ_ASSERT(cond)          \
    do {                             \
        if (!(cond)) __builtin_trap(); \
    } while (0)
#else
#define SURGEQ_ASSERT(cond) \
    do {                    \
    } while (0)
#endif

#endif  // SURGEQ_CONFIG_HPP
