// Sliding-window maximum with a monotonic deque.
//
// What it is
//   Tracks max(value) over samples whose time is in (now - window, now].
//   The deque (a RingBuffer) keeps samples with strictly increasing time and
//   strictly decreasing value from front to back. A new sample first removes
//   every back sample whose value is <= its own (they can never be the max
//   again: the new one is both newer and at least as large). Old samples fall
//   off the front when they leave the window. The front is always the max.
//   Used for "max queue depth in the last N ms" on the dashboard. It cannot
//   compute percentiles: it throws non-extreme samples away.
//
// Costs: add and expire amortised O(1) (each sample enters and leaves once);
//        max O(1). Single add worst case O(n).
// Memory: caller-provided Sample[capacity]. If more than `capacity` samples
//   would be retained (only possible when values strictly decrease within one
//   window), the oldest is dropped and overflowed() becomes true.
#ifndef SURGEQ_DS_MONOTONIC_WINDOW_HPP
#define SURGEQ_DS_MONOTONIC_WINDOW_HPP

#include <cstdint>

#include "surgeq/ds/ring_buffer.hpp"
#include "surgeq/status.hpp"

namespace surgeq {
namespace ds {

class MonotonicMaxWindow {
public:
    struct Sample {
        std::int64_t time;
        std::int64_t value;
    };

    Status init(Sample* storage, std::uint32_t capacity, std::int64_t window) {
        if (window <= 0) return Status::InvalidArgument;
        window_ = window;
        overflowed_ = false;
        lastTime_ = INT64_MIN_VALUE;
        return ring_.init(storage, capacity);
    }

    // Times must be non-decreasing. A sample at the same time as the previous
    // one replaces it if larger (keeps times strictly increasing in the deque).
    Status add(std::int64_t time, std::int64_t value) {
        if (time < lastTime_) return Status::InvalidArgument;
        lastTime_ = time;
        expire(time);
        Sample back{0, 0};
        while (!ring_.empty()) {
            back = *ring_.back();
            if (back.value > value) break;
            (void)ring_.pop_back(nullptr);
        }
        if (!ring_.empty() && ring_.back()->time == time) return Status::Ok;  // larger same-time sample stays
        if (ring_.full()) {
            (void)ring_.pop_front(nullptr);
            overflowed_ = true;
        }
        return ring_.push_back(Sample{time, value});
    }

    // Drops samples with time <= now - window.
    void expire(std::int64_t now) {
        while (!ring_.empty() && ring_.front()->time <= now - window_) (void)ring_.pop_front(nullptr);
    }

    bool empty() const { return ring_.empty(); }
    // Max over the window as of the last add/expire; returns false if empty.
    bool max(std::int64_t* out) const {
        if (ring_.empty()) return false;
        *out = ring_.front()->value;
        return true;
    }
    bool overflowed() const { return overflowed_; }
    std::uint32_t retained() const { return ring_.size(); }

    bool check_invariants() const {
        for (std::uint32_t i = 1; i < ring_.size(); ++i) {
            const Sample* a = ring_.at(i - 1);
            const Sample* b = ring_.at(i);
            if (!(a->time < b->time && a->value > b->value)) return false;
        }
        return ring_.check_invariants();
    }

private:
    static constexpr std::int64_t INT64_MIN_VALUE = -9223372036854775807LL - 1;
    RingBuffer<Sample> ring_;
    std::int64_t window_ = 1;
    std::int64_t lastTime_ = INT64_MIN_VALUE;
    bool overflowed_ = false;
};

}  // namespace ds
}  // namespace surgeq

#endif  // SURGEQ_DS_MONOTONIC_WINDOW_HPP
