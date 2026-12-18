// Indexed binary heap over job slots.
//
// What it is
//   A binary heap of (key, slot) entries plus an inverse map pos[slot] that
//   says where each slot sits in the heap array. The inverse map is what makes
//   remove(slot) and update(slot, key) O(log n): we can find any member
//   directly instead of scanning.
//
// Ordering
//   Less::before(a, b) must be a strict weak ordering on Key ("a comes out
//   first"). When neither key is before the other, the lower slot comes out
//   first. That makes the pop order a total order, so it is identical on every
//   compiler and never depends on insertion history.
//   For a max-heap, write a Less whose before() returns a > b.
//
// Memory
//   The heap does not allocate. The caller gives it two arrays:
//     Entry        heap[capacity]   the binary heap itself
//     std::uint32_t pos[slotLimit]  slot -> heap index, or kNotInHeap
//   Later these come from the per-policy arena; in tests they are plain arrays.
//   capacity may be smaller than slotLimit (a heap of at most 8,192 ready jobs
//   whose slot ids range over a larger slab).
//
// Invariants (checked by check_invariants()):
//   I1  size <= capacity
//   I2  for every i > 0: !comes_before(heap[i], heap[parent(i)])
//   I3  for every i < size: pos[heap[i].slot] == i
//   I4  exactly size slots have pos != kNotInHeap
//
// Costs: top O(1); push, pop, remove, update O(log n); build O(n);
//        contains O(1); clear O(n); check_invariants O(n + slotLimit).
#ifndef SURGEQ_DS_INDEXED_HEAP_HPP
#define SURGEQ_DS_INDEXED_HEAP_HPP

#include <cstdint>
#include <type_traits>

#include "surgeq/config.hpp"
#include "surgeq/status.hpp"

namespace surgeq {
namespace ds {

template <typename Key, typename Less>
class IndexedHeap {
    static_assert(std::is_trivially_copyable<Key>::value, "heap keys must be plain data");

public:
    struct Entry {
        Key key;
        std::uint32_t slot;
    };

    static constexpr std::uint32_t kNotInHeap = 0xFFFFFFFFu;

    IndexedHeap() = default;
    IndexedHeap(const IndexedHeap&) = delete;
    IndexedHeap& operator=(const IndexedHeap&) = delete;

    // Attaches storage and empties the heap. Every pos[] entry is reset.
    Status init(Entry* heapStorage, std::uint32_t capacity, std::uint32_t* posStorage, std::uint32_t slotLimit) {
        if (heapStorage == nullptr || posStorage == nullptr || capacity == 0 || slotLimit == 0 ||
            slotLimit == kNotInHeap) {
            return Status::InvalidArgument;
        }
        heap_ = heapStorage;
        pos_ = posStorage;
        capacity_ = capacity;
        slotLimit_ = slotLimit;
        size_ = 0;
        for (std::uint32_t s = 0; s < slotLimit_; ++s) pos_[s] = kNotInHeap;
        return Status::Ok;
    }

    std::uint32_t size() const { return size_; }
    std::uint32_t capacity() const { return capacity_; }
    std::uint32_t slot_limit() const { return slotLimit_; }
    bool empty() const { return size_ == 0; }
    bool full() const { return size_ == capacity_; }

    bool contains(std::uint32_t slot) const { return slot < slotLimit_ && pos_[slot] != kNotInHeap; }

    // Heap index of a member (for the heap X-ray view), or kNotInHeap.
    std::uint32_t index_of(std::uint32_t slot) const { return slot < slotLimit_ ? pos_[slot] : kNotInHeap; }

    // Read-only view of the heap array, for visualisation and tests.
    const Entry* entries() const { return heap_; }

    // Returns the first entry without removing it; nullptr when empty.
    const Entry* top() const { return size_ == 0 ? nullptr : &heap_[0]; }

    // Current key of a member; nullptr if the slot is not in the heap.
    const Key* key_of(std::uint32_t slot) const { return contains(slot) ? &heap_[pos_[slot]].key : nullptr; }

    Status push(std::uint32_t slot, const Key& key) {
        if (slot >= slotLimit_) return Status::InvalidSlot;
        if (pos_[slot] != kNotInHeap) return Status::AlreadyPresent;
        if (size_ == capacity_) return Status::Full;
        const std::uint32_t i = size_++;
        heap_[i].key = key;
        heap_[i].slot = slot;
        pos_[slot] = i;
        sift_up(i);
        return Status::Ok;
    }

    // Removes the first entry. out may be nullptr.
    Status pop(Entry* out) {
        if (size_ == 0) return Status::Empty;
        if (out != nullptr) *out = heap_[0];
        remove_at(0);
        return Status::Ok;
    }

    // Removes an arbitrary member. outKey may be nullptr.
    Status remove(std::uint32_t slot, Key* outKey) {
        if (slot >= slotLimit_) return Status::InvalidSlot;
        const std::uint32_t i = pos_[slot];
        if (i == kNotInHeap) return Status::NotPresent;
        if (outKey != nullptr) *outKey = heap_[i].key;
        remove_at(i);
        return Status::Ok;
    }

    // Changes a member's key and restores heap order in either direction.
    Status update(std::uint32_t slot, const Key& key) {
        if (slot >= slotLimit_) return Status::InvalidSlot;
        const std::uint32_t i = pos_[slot];
        if (i == kNotInHeap) return Status::NotPresent;
        heap_[i].key = key;
        restore(i);
        return Status::Ok;
    }

    // Replaces the contents with n entries in O(n) (Floyd's heapify).
    // Fails without changing anything if n > capacity, a slot is out of range,
    // or a slot appears twice.
    Status build(const Entry* entries, std::uint32_t n) {
        if (n > capacity_) return Status::Full;
        if (n > 0 && entries == nullptr) return Status::InvalidArgument;
        for (std::uint32_t k = 0; k < n; ++k) {
            if (entries[k].slot >= slotLimit_) return Status::InvalidSlot;
        }
        clear();
        for (std::uint32_t k = 0; k < n; ++k) {
            const std::uint32_t s = entries[k].slot;
            if (pos_[s] != kNotInHeap) {  // duplicate: undo and report
                clear_first(k);
                return Status::AlreadyPresent;
            }
            heap_[k] = entries[k];
            pos_[s] = k;
        }
        size_ = n;
        if (n > 1) {
            for (std::uint32_t i = parent(n - 1) + 1; i-- > 0;) sift_down(i);
        }
        return Status::Ok;
    }

    // Empties the heap in O(size) by resetting only the members' pos entries.
    void clear() {
        for (std::uint32_t i = 0; i < size_; ++i) pos_[heap_[i].slot] = kNotInHeap;
        size_ = 0;
    }

    // Full structural check; returns false on the first broken invariant.
    bool check_invariants() const {
        if (size_ > capacity_) return false;
        for (std::uint32_t i = 0; i < size_; ++i) {
            const std::uint32_t s = heap_[i].slot;
            if (s >= slotLimit_ || pos_[s] != i) return false;
            if (i > 0 && comes_before(heap_[i], heap_[parent(i)])) return false;
        }
        std::uint32_t members = 0;
        for (std::uint32_t s = 0; s < slotLimit_; ++s) {
            if (pos_[s] != kNotInHeap) {
                if (pos_[s] >= size_ || heap_[pos_[s]].slot != s) return false;
                ++members;
            }
        }
        return members == size_;
    }

    // Exposed so tests and policies can use the exact same total order.
    static bool comes_before(const Entry& a, const Entry& b) {
        if (Less::before(a.key, b.key)) return true;
        if (Less::before(b.key, a.key)) return false;
        return a.slot < b.slot;
    }

private:
    static std::uint32_t parent(std::uint32_t i) { return (i - 1u) / 2u; }

    // The one place entries move. Keeps pos[] in step with heap[].
    void swap_entries(std::uint32_t a, std::uint32_t b) {
        const Entry tmp = heap_[a];
        heap_[a] = heap_[b];
        heap_[b] = tmp;
        pos_[heap_[a].slot] = a;
        pos_[heap_[b].slot] = b;
    }

    void sift_up(std::uint32_t i) {
        while (i > 0) {
            const std::uint32_t p = parent(i);
            if (!comes_before(heap_[i], heap_[p])) break;
            swap_entries(i, p);
            i = p;
        }
    }

    void sift_down(std::uint32_t i) {
        for (;;) {
            const std::uint32_t l = 2u * i + 1u;
            if (l >= size_) break;
            const std::uint32_t r = l + 1u;
            std::uint32_t best = l;
            if (r < size_ && comes_before(heap_[r], heap_[l])) best = r;
            if (!comes_before(heap_[best], heap_[i])) break;
            swap_entries(i, best);
            i = best;
        }
    }

    // After the entry at i changed, move it whichever way is needed.
    void restore(std::uint32_t i) {
        if (i > 0 && comes_before(heap_[i], heap_[parent(i)])) {
            sift_up(i);
        } else {
            sift_down(i);
        }
    }

    // Remove the entry at heap index i: move the last entry into the hole and
    // restore order. The moved entry may need to go UP (it came from another
    // subtree), so sifting only down would be wrong.
    void remove_at(std::uint32_t i) {
        SURGEQ_ASSERT(i < size_);
        const std::uint32_t last = size_ - 1u;
        pos_[heap_[i].slot] = kNotInHeap;
        if (i != last) {
            heap_[i] = heap_[last];
            pos_[heap_[i].slot] = i;
        }
        size_ = last;
        if (i < size_) restore(i);
    }

    void clear_first(std::uint32_t n) {
        for (std::uint32_t k = 0; k < n; ++k) pos_[heap_[k].slot] = kNotInHeap;
        size_ = 0;
    }

    Entry* heap_ = nullptr;
    std::uint32_t* pos_ = nullptr;
    std::uint32_t capacity_ = 0;
    std::uint32_t slotLimit_ = 0;
    std::uint32_t size_ = 0;
};

// Ready-made orderings for plain integer keys.
template <typename T>
struct MinFirst {
    static bool before(const T& a, const T& b) { return a < b; }
};
template <typename T>
struct MaxFirst {
    static bool before(const T& a, const T& b) { return a > b; }
};

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_INDEXED_HEAP_HPP
