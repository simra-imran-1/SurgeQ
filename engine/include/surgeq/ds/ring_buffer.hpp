// Fixed-capacity circular queue (ring buffer), usable at both ends.
//
// What it is
//   Elements live in one contiguous array of `capacity` items. `head` is the
//   index of the front element and `size` is how many are stored; the back is
//   at (head + size - 1) wrapped around. FIFO uses push_back + pop_front; the
//   monotonic deque (P1, later) also needs pop_back.
//
// Memory
//   Caller-provided T storage[capacity]. Nothing is allocated, nothing is ever
//   silently overwritten: pushing into a full ring returns Status::Full.
//   capacity does not have to be a power of two; wrapping uses a compare and
//   subtract instead of %, which is cheaper and avoids division.
//
// Invariants (checked by check_invariants()):
//   R1  0 <= size <= capacity
//   R2  head < capacity (when capacity > 0)
//
// Costs: push/pop at either end O(1); at(i) O(1); clear O(1).
#ifndef SURGEQ_DS_RING_BUFFER_HPP
#define SURGEQ_DS_RING_BUFFER_HPP

#include <cstdint>
#include <type_traits>

#include "surgeq/config.hpp"
#include "surgeq/status.hpp"

namespace surgeq {
namespace ds {

template <typename T>
class RingBuffer {
    static_assert(std::is_trivially_copyable<T>::value, "ring elements must be plain data");

public:
    RingBuffer() = default;
    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    Status init(T* storage, std::uint32_t capacity) {
        if (storage == nullptr || capacity == 0) return Status::InvalidArgument;
        data_ = storage;
        capacity_ = capacity;
        head_ = 0;
        size_ = 0;
        return Status::Ok;
    }

    std::uint32_t size() const { return size_; }
    std::uint32_t capacity() const { return capacity_; }
    bool empty() const { return size_ == 0; }
    bool full() const { return size_ == capacity_; }

    Status push_back(const T& v) {
        if (size_ == capacity_) return Status::Full;
        data_[wrap(head_ + size_)] = v;
        ++size_;
        return Status::Ok;
    }

    Status push_front(const T& v) {
        if (size_ == capacity_) return Status::Full;
        head_ = (head_ == 0) ? capacity_ - 1u : head_ - 1u;
        data_[head_] = v;
        ++size_;
        return Status::Ok;
    }

    // out may be nullptr.
    Status pop_front(T* out) {
        if (size_ == 0) return Status::Empty;
        if (out != nullptr) *out = data_[head_];
        head_ = wrap(head_ + 1u);
        --size_;
        return Status::Ok;
    }

    Status pop_back(T* out) {
        if (size_ == 0) return Status::Empty;
        const std::uint32_t back = wrap(head_ + size_ - 1u);
        if (out != nullptr) *out = data_[back];
        --size_;
        return Status::Ok;
    }

    // nullptr when empty.
    const T* front() const { return size_ == 0 ? nullptr : &data_[head_]; }
    const T* back() const { return size_ == 0 ? nullptr : &data_[wrap(head_ + size_ - 1u)]; }

    // i-th element counted from the front; nullptr if i >= size.
    const T* at(std::uint32_t i) const { return i < size_ ? &data_[wrap(head_ + i)] : nullptr; }
    T* at_mut(std::uint32_t i) { return i < size_ ? &data_[wrap(head_ + i)] : nullptr; }

    void clear() {
        head_ = 0;
        size_ = 0;
    }

    bool check_invariants() const {
        if (data_ == nullptr || capacity_ == 0) return size_ == 0 && head_ == 0;
        return size_ <= capacity_ && head_ < capacity_;
    }

private:
    // Valid for 0 <= i < 2 * capacity, which is all we ever pass. Written in
    // 64 bits so head + size cannot overflow even at capacity near 2^32.
    std::uint32_t wrap(std::uint64_t i) const {
        SURGEQ_ASSERT(i < 2ull * capacity_);
        return static_cast<std::uint32_t>(i >= capacity_ ? i - capacity_ : i);
    }

    T* data_ = nullptr;
    std::uint32_t capacity_ = 0;
    std::uint32_t head_ = 0;
    std::uint32_t size_ = 0;
};

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_RING_BUFFER_HPP
