// Doubly linked list over slot indices, stored in two arrays.
//
// What it is
//   next[slot] and prev[slot] link the members; head and tail are slot ids.
//   Because links live in arrays indexed by slot, unlinking a known slot is
//   O(1) with no search and no pointers. A slot not in the list has
//   next == prev == kNotLinked (distinct from kEnd, which marks list ends).
//   Used for: dead-letter inspection list, producer pending queue (FIFO with
//   removal from the middle on timeout), recent-dedupe order.
//
// Memory (caller-provided): std::uint32_t next[slotLimit], prev[slotLimit].
//
// Invariants (check_invariants)
//   L1  walking next from head visits exactly size slots and ends at tail
//   L2  for consecutive a -> b: prev[b] == a; prev[head] == next[tail] == kEnd
//   L3  every other slot has next == prev == kNotLinked
//
// Costs: push_front/push_back/remove/contains O(1); traversal O(n).
#ifndef SURGEQ_DS_INDEX_LIST_HPP
#define SURGEQ_DS_INDEX_LIST_HPP

#include <cstdint>

#include "surgeq/status.hpp"

namespace surgeq {
namespace ds {

class IndexList {
public:
    static constexpr std::uint32_t kEnd = 0xFFFFFFFFu;
    static constexpr std::uint32_t kNotLinked = 0xFFFFFFFEu;

    IndexList() = default;
    IndexList(const IndexList&) = delete;
    IndexList& operator=(const IndexList&) = delete;

    Status init(std::uint32_t* next, std::uint32_t* prev, std::uint32_t slotLimit) {
        if (next == nullptr || prev == nullptr || slotLimit == 0 || slotLimit >= kNotLinked) {
            return Status::InvalidArgument;
        }
        next_ = next;
        prev_ = prev;
        slotLimit_ = slotLimit;
        for (std::uint32_t i = 0; i < slotLimit; ++i) next_[i] = prev_[i] = kNotLinked;
        head_ = tail_ = kEnd;
        size_ = 0;
        return Status::Ok;
    }

    std::uint32_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    std::uint32_t front() const { return head_; }  // kEnd when empty
    std::uint32_t back() const { return tail_; }
    bool contains(std::uint32_t s) const { return s < slotLimit_ && next_[s] != kNotLinked; }
    std::uint32_t next_of(std::uint32_t s) const { return contains(s) ? next_[s] : kEnd; }
    std::uint32_t prev_of(std::uint32_t s) const { return contains(s) ? prev_[s] : kEnd; }

    Status push_back(std::uint32_t s) {
        const Status st = check_new(s);
        if (st != Status::Ok) return st;
        prev_[s] = tail_;
        next_[s] = kEnd;
        if (tail_ == kEnd) head_ = s; else next_[tail_] = s;
        tail_ = s;
        ++size_;
        return Status::Ok;
    }

    Status push_front(std::uint32_t s) {
        const Status st = check_new(s);
        if (st != Status::Ok) return st;
        next_[s] = head_;
        prev_[s] = kEnd;
        if (head_ == kEnd) tail_ = s; else prev_[head_] = s;
        head_ = s;
        ++size_;
        return Status::Ok;
    }

    Status remove(std::uint32_t s) {
        if (s >= slotLimit_) return Status::InvalidSlot;
        if (next_[s] == kNotLinked) return Status::NotPresent;
        const std::uint32_t p = prev_[s], n = next_[s];
        if (p == kEnd) head_ = n; else next_[p] = n;
        if (n == kEnd) tail_ = p; else prev_[n] = p;
        next_[s] = prev_[s] = kNotLinked;
        --size_;
        return Status::Ok;
    }

    // Removes and returns the head; kEnd if empty.
    std::uint32_t pop_front() {
        const std::uint32_t s = head_;
        if (s != kEnd) (void)remove(s);
        return s;
    }

    void clear() {
        for (std::uint32_t s = head_; s != kEnd;) {
            const std::uint32_t n = next_[s];
            next_[s] = prev_[s] = kNotLinked;
            s = n;
        }
        head_ = tail_ = kEnd;
        size_ = 0;
    }

    bool check_invariants() const {
        std::uint32_t count = 0, prev = kEnd;
        for (std::uint32_t s = head_; s != kEnd; s = next_[s]) {
            if (s >= slotLimit_ || prev_[s] != prev) return false;
            if (++count > size_) return false;  // cycle or size mismatch
            prev = s;
        }
        if (count != size_ || prev != tail_) return false;
        std::uint32_t linked = 0;
        for (std::uint32_t i = 0; i < slotLimit_; ++i) {
            const bool n = next_[i] != kNotLinked, p = prev_[i] != kNotLinked;
            if (n != p) return false;
            if (n) ++linked;
        }
        return linked == size_;
    }

private:
    Status check_new(std::uint32_t s) const {
        if (s >= slotLimit_) return Status::InvalidSlot;
        if (next_[s] != kNotLinked) return Status::AlreadyPresent;
        return Status::Ok;
    }

    std::uint32_t* next_ = nullptr;
    std::uint32_t* prev_ = nullptr;
    std::uint32_t slotLimit_ = 0;
    std::uint32_t head_ = kEnd;
    std::uint32_t tail_ = kEnd;
    std::uint32_t size_ = 0;
};

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_INDEX_LIST_HPP
