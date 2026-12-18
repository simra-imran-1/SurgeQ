// Open-addressing hash map with linear probing and backward-shift deletion.
//
// What it is
//   One array of `capacity` buckets (capacity is a power of two). A key goes
//   to bucket hash(key) & (capacity - 1); on collision it moves right
//   (wrapping) to the next empty bucket. Lookups follow the same path and stop
//   at an empty bucket.
//
// Deletion without tombstones
//   Instead of leaving a TOMBSTONE marker (which slowly fills the table and
//   needs periodic rebuilds), erase() shifts later entries of the same probe
//   run back into the hole. Afterwards the table looks exactly as if the key
//   had never been inserted, so probe lengths never degrade. This replaces the
//   plan's EMPTY/OCCUPIED/TOMBSTONE design; see docs/DECISIONS.md.
//
// Load limit
//   size is capped at 3/4 of capacity; insert reports Status::Full beyond
//   that. Size the table for the worst case up front: it never grows while a
//   simulation is running.
//
// Keys are compared in full with Traits::equal, never by hash alone.
// Traits must provide:   static std::uint64_t hash(const Key&);
//                        static bool equal(const Key&, const Key&);
//
// Costs: expected O(1) find/insert/erase at load <= 3/4; worst case O(n).
#ifndef SURGEQ_DS_HASH_MAP_HPP
#define SURGEQ_DS_HASH_MAP_HPP

#include <cstdint>
#include <type_traits>

#include "surgeq/rng.hpp"
#include "surgeq/status.hpp"

namespace surgeq {
namespace ds {

// Default traits for integer keys: SplitMix64 mixing, so sequential ids
// spread across the table.
template <typename Key>
struct IntKeyTraits {
    static std::uint64_t hash(const Key& k) { return mix64(static_cast<std::uint64_t>(k)); }
    static bool equal(const Key& a, const Key& b) { return a == b; }
};

template <typename Key, typename Value, typename Traits = IntKeyTraits<Key>>
class HashMap {
    static_assert(std::is_trivially_copyable<Key>::value, "keys must be plain data");
    static_assert(std::is_trivially_copyable<Value>::value, "values must be plain data");

public:
    struct Bucket {
        Key key;
        Value value;
        std::uint8_t used;  // 0 = empty, 1 = occupied
    };

    HashMap() = default;
    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;

    // capacity must be a power of two >= 2.
    Status init(Bucket* buckets, std::uint32_t capacity) {
        if (buckets == nullptr || capacity < 2 || (capacity & (capacity - 1u)) != 0) return Status::InvalidArgument;
        b_ = buckets;
        capacity_ = capacity;
        mask_ = capacity - 1u;
        maxSize_ = capacity - capacity / 4u;
        clear();
        return Status::Ok;
    }

    void clear() {
        for (std::uint32_t i = 0; i < capacity_; ++i) b_[i].used = 0;
        size_ = 0;
    }

    std::uint32_t size() const { return size_; }
    std::uint32_t capacity() const { return capacity_; }
    std::uint32_t max_size() const { return maxSize_; }
    bool empty() const { return size_ == 0; }

    // Pointer to the stored value, or nullptr. Invalidated by insert/erase.
    Value* find(const Key& k) {
        const std::uint32_t i = locate(k);
        return i == kNone ? nullptr : &b_[i].value;
    }
    const Value* find(const Key& k) const {
        const std::uint32_t i = locate(k);
        return i == kNone ? nullptr : &b_[i].value;
    }
    bool contains(const Key& k) const { return locate(k) != kNone; }

    // Inserts a new key. AlreadyPresent leaves the old value unchanged.
    Status insert(const Key& k, const Value& v) {
        std::uint32_t i = home(k);
        while (b_[i].used != 0) {
            if (Traits::equal(b_[i].key, k)) return Status::AlreadyPresent;
            i = (i + 1u) & mask_;
        }
        if (size_ >= maxSize_) return Status::Full;
        b_[i].key = k;
        b_[i].value = v;
        b_[i].used = 1;
        ++size_;
        return Status::Ok;
    }

    // Inserts or overwrites.
    Status assign(const Key& k, const Value& v) {
        Value* existing = find(k);
        if (existing != nullptr) {
            *existing = v;
            return Status::Ok;
        }
        return insert(k, v);
    }

    Status erase(const Key& k, Value* out) {
        std::uint32_t hole = locate(k);
        if (hole == kNone) return Status::NotPresent;
        if (out != nullptr) *out = b_[hole].value;
        // Backward shift: walk the rest of the probe run. An entry at j may
        // move into the hole only if its home bucket is not cyclically inside
        // (hole, j], i.e. moving it does not put it before its own home.
        std::uint32_t j = hole;
        for (;;) {
            j = (j + 1u) & mask_;
            if (b_[j].used == 0) break;
            const std::uint32_t h = home(b_[j].key);
            const bool homeInRange = (hole <= j) ? (hole < h && h <= j) : (hole < h || h <= j);
            if (!homeInRange) {
                b_[hole] = b_[j];
                hole = j;
            }
        }
        b_[hole].used = 0;
        --size_;
        return Status::Ok;
    }

    // Iteration over raw buckets (order is hash order: deterministic, but
    // not meaningful).
    const Bucket* buckets() const { return b_; }

    // Every occupied entry is reachable from its home with no empty bucket in
    // between, there are no duplicate keys, and size matches.
    bool check_invariants() const {
        std::uint32_t count = 0;
        for (std::uint32_t i = 0; i < capacity_; ++i) {
            if (b_[i].used == 0) continue;
            ++count;
            for (std::uint32_t p = home(b_[i].key); p != i; p = (p + 1u) & mask_) {
                if (b_[p].used == 0) return false;
                if (Traits::equal(b_[p].key, b_[i].key)) return false;  // duplicate
            }
        }
        return count == size_ && size_ <= maxSize_;
    }

private:
    static constexpr std::uint32_t kNone = 0xFFFFFFFFu;

    std::uint32_t home(const Key& k) const { return static_cast<std::uint32_t>(Traits::hash(k)) & mask_; }

    std::uint32_t locate(const Key& k) const {
        if (capacity_ == 0) return kNone;
        std::uint32_t i = home(k);
        // size <= 3/4 capacity guarantees an empty bucket, so this terminates.
        while (b_[i].used != 0) {
            if (Traits::equal(b_[i].key, k)) return i;
            i = (i + 1u) & mask_;
        }
        return kNone;
    }

    Bucket* b_ = nullptr;
    std::uint32_t capacity_ = 0;
    std::uint32_t mask_ = 0;
    std::uint32_t maxSize_ = 0;
    std::uint32_t size_ = 0;
};

// A set is a map with a one-byte dummy value.
template <typename Key, typename Traits = IntKeyTraits<Key>>
using HashSet = HashMap<Key, std::uint8_t, Traits>;

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_HASH_MAP_HPP
