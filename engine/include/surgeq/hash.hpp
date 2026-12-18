// Canonical 64-bit hash for parity checks (FNV-1a over little-endian bytes).
//
// Values are always fed as explicit little-endian byte sequences, never by
// hashing raw struct memory, so padding and compiler layout cannot leak in.
#ifndef SURGEQ_HASH_HPP
#define SURGEQ_HASH_HPP

#include <cstdint>

namespace surgeq {

class Fnv1a64 {
public:
    static constexpr std::uint64_t kOffset = 0xCBF29CE484222325ull;
    static constexpr std::uint64_t kPrime = 0x00000100000001B3ull;

    void add_byte(std::uint8_t b) {
        h_ ^= b;
        h_ *= kPrime;
    }
    void add_u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) add_byte(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFFu));
    }
    void add_u64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) add_byte(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFFu));
    }
    void add_i64(std::int64_t v) { add_u64(static_cast<std::uint64_t>(v)); }

    std::uint64_t value() const { return h_; }

private:
    std::uint64_t h_ = kOffset;
};

// Writes v as exactly 16 lowercase hex digits plus a terminating NUL.
// out must have room for 17 chars.
inline void to_hex16(std::uint64_t v, char* out) {
    const char* digits = "0123456789abcdef";
    for (int i = 15; i >= 0; --i) {
        out[i] = digits[v & 0xFu];
        v >>= 4;
    }
    out[16] = '\0';
}

}  // namespace surgeq

#endif  // SURGEQ_HASH_HPP
