// Owned fixed-size array: the engine's only use of dynamic memory.
//
// Allocated once when a run is created (sizes come from validated config),
// never resized, freed when the run is destroyed. new (std::nothrow) means an
// allocation failure is reported as a Status instead of an exception.
#ifndef SURGEQ_BUFFER_HPP
#define SURGEQ_BUFFER_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>

#include "surgeq/status.hpp"

namespace surgeq {

template <typename T>
class Buffer {
    static_assert(std::is_trivially_copyable<T>::value, "Buffer holds plain data only");

public:
    Buffer() = default;
    ~Buffer() { release(); }
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    // Allocates n zero-filled elements (n may be 0). Frees any previous array.
    Status allocate(std::uint32_t n) {
        release();
        if (n == 0) return Status::Ok;
        data_ = new (std::nothrow) T[n];
        if (data_ == nullptr) return Status::Full;
        std::memset(static_cast<void*>(data_), 0, sizeof(T) * static_cast<std::size_t>(n));
        size_ = n;
        return Status::Ok;
    }

    void release() {
        delete[] data_;
        data_ = nullptr;
        size_ = 0;
    }

    T* data() { return data_; }
    const T* data() const { return data_; }
    std::uint32_t size() const { return size_; }
    T& operator[](std::uint32_t i) { return data_[i]; }
    const T& operator[](std::uint32_t i) const { return data_[i]; }
    std::size_t bytes() const { return sizeof(T) * static_cast<std::size_t>(size_); }

private:
    T* data_ = nullptr;
    std::uint32_t size_ = 0;
};

}  // namespace surgeq

#endif  // SURGEQ_BUFFER_HPP
