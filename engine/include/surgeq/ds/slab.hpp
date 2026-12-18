// Slab allocator with a free list and generation-checked handles.
//
// What it is
//   A fixed array of `capacity` records. Free slots are chained through
//   next_free[] (a singly linked free list stored in an array), so allocate
//   and release are O(1). Each slot has a generation counter that changes on
//   every release, and a Handle is (index, generation). A handle to a slot that
//   has since been released and reused no longer matches, so stale timer
//   entries can't touch the wrong job.
//
// Memory (caller-provided)
//   T            items[capacity]
//   std::uint32_t gen[capacity]        even = free, odd = live
//   std::uint32_t nextFree[capacity]   free-list links (kNone ends the list)
//
// Invariants (check_invariants)
//   S1  live count + free-list length == capacity
//   S2  every free-list slot has an even generation, every other slot odd
//   S3  the free list has no cycles and no duplicates
//
// Costs: allocate/release/get O(1); check_invariants O(capacity).
// Generation overflow: after 2^31 reuses of one slot the generation would
// wrap; allocate() reports Status::Full for that slot's chain instead (never
// reached with the engine's caps).
#ifndef SURGEQ_DS_SLAB_HPP
#define SURGEQ_DS_SLAB_HPP

#include <cstdint>
#include <type_traits>

#include "surgeq/status.hpp"

namespace surgeq {
namespace ds {

struct Handle {
    std::uint32_t index;
    std::uint32_t gen;
};

constexpr Handle kInvalidHandle{0xFFFFFFFFu, 0};

inline bool operator==(const Handle& a, const Handle& b) { return a.index == b.index && a.gen == b.gen; }
inline bool operator!=(const Handle& a, const Handle& b) { return !(a == b); }

template <typename T>
class Slab {
    static_assert(std::is_trivially_copyable<T>::value, "slab records must be plain data");

public:
    static constexpr std::uint32_t kNone = 0xFFFFFFFFu;

    Slab() = default;
    Slab(const Slab&) = delete;
    Slab& operator=(const Slab&) = delete;

    Status init(T* items, std::uint32_t* gen, std::uint32_t* nextFree, std::uint32_t capacity) {
        if (items == nullptr || gen == nullptr || nextFree == nullptr || capacity == 0 || capacity == kNone) {
            return Status::InvalidArgument;
        }
        items_ = items;
        gen_ = gen;
        next_ = nextFree;
        capacity_ = capacity;
        reset();
        return Status::Ok;
    }

    // Frees everything. Generations are kept (bumped to even) so old handles
    // stay invalid after a reset.
    void reset() {
        for (std::uint32_t i = 0; i < capacity_; ++i) {
            if ((gen_[i] & 1u) != 0) ++gen_[i];
            next_[i] = (i + 1u < capacity_) ? i + 1u : kNone;
        }
        freeHead_ = 0;
        live_ = 0;
    }

    std::uint32_t capacity() const { return capacity_; }
    std::uint32_t live() const { return live_; }
    bool full() const { return freeHead_ == kNone; }

    // Takes a free slot, zero-initialises the record and returns its handle.
    Status allocate(Handle* out) {
        if (out == nullptr) return Status::InvalidArgument;
        if (freeHead_ == kNone) return Status::Full;
        const std::uint32_t i = freeHead_;
        if (gen_[i] == 0xFFFFFFFEu) return Status::Full;  // generation exhausted
        freeHead_ = next_[i];
        next_[i] = kNone;
        ++gen_[i];  // even -> odd: live
        items_[i] = T{};
        ++live_;
        *out = Handle{i, gen_[i]};
        return Status::Ok;
    }

    Status release(Handle h) {
        if (!is_live(h)) return h.index < capacity_ ? Status::NotPresent : Status::InvalidSlot;
        ++gen_[h.index];  // odd -> even: free
        next_[h.index] = freeHead_;
        freeHead_ = h.index;
        --live_;
        return Status::Ok;
    }

    bool is_live(Handle h) const { return h.index < capacity_ && gen_[h.index] == h.gen && (h.gen & 1u) != 0; }

    // nullptr for a stale or invalid handle.
    T* get(Handle h) { return is_live(h) ? &items_[h.index] : nullptr; }
    const T* get(Handle h) const { return is_live(h) ? &items_[h.index] : nullptr; }

    // Handle of a live slot by index (for iteration); kInvalidHandle if free.
    Handle handle_at(std::uint32_t index) const {
        if (index >= capacity_ || (gen_[index] & 1u) == 0) return kInvalidHandle;
        return Handle{index, gen_[index]};
    }

    bool check_invariants() const {
        std::uint32_t freeCount = 0;
        for (std::uint32_t i = freeHead_; i != kNone; i = next_[i]) {
            if (i >= capacity_ || (gen_[i] & 1u) != 0) return false;
            if (++freeCount > capacity_) return false;  // cycle
        }
        std::uint32_t evenCount = 0;
        for (std::uint32_t i = 0; i < capacity_; ++i) {
            if ((gen_[i] & 1u) == 0) ++evenCount;
        }
        return freeCount == evenCount && freeCount + live_ == capacity_;
    }

private:
    T* items_ = nullptr;
    std::uint32_t* gen_ = nullptr;
    std::uint32_t* next_ = nullptr;
    std::uint32_t capacity_ = 0;
    std::uint32_t freeHead_ = kNone;
    std::uint32_t live_ = 0;
};

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_SLAB_HPP
