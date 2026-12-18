#include "surgeq/hello.hpp"

#include "surgeq/ds/indexed_heap.hpp"
#include "surgeq/ds/ring_buffer.hpp"
#include "surgeq/hash.hpp"
#include "surgeq/rng.hpp"

namespace surgeq {
namespace {

using HelloHeap = ds::IndexedHeap<std::uint64_t, ds::MinFirst<std::uint64_t>>;

// Static storage: the engine does not use the heap allocator for this check.
HelloHeap::Entry gHeapStorage[kHelloMaxOps];
std::uint32_t gPosStorage[kHelloMaxOps];
std::uint32_t gRingStorage[kHelloMaxOps];

constexpr std::uint64_t kHelloTag = 0x48454C4C4FULL;  // "HELLO"

}  // namespace

Status hello_hash(std::uint64_t seed, std::uint32_t n, std::uint64_t* outHash) {
    if (outHash == nullptr || n == 0 || n > kHelloMaxOps) return Status::InvalidArgument;

    HelloHeap heap;
    ds::RingBuffer<std::uint32_t> ring;
    if (heap.init(gHeapStorage, kHelloMaxOps, gPosStorage, kHelloMaxOps) != Status::Ok) return Status::InvalidArgument;
    if (ring.init(gRingStorage, kHelloMaxOps) != Status::Ok) return Status::InvalidArgument;

    Rng rng(seed, kHelloTag);
    Fnv1a64 h;
    h.add_u32(n);
    h.add_u64(seed);

    for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint64_t op = rng.below(16);
        if (op < 8) {
            // Small key range on purpose: many ties, so the slot tie-break is exercised.
            const std::uint64_t key = rng.below(1000);
            h.add_u32(static_cast<std::uint32_t>(heap.push(i, key)));
            h.add_u32(static_cast<std::uint32_t>(ring.push_back(i)));
        } else if (op < 10) {
            HelloHeap::Entry e{0, 0};
            if (heap.pop(&e) == Status::Ok) {
                h.add_u64(e.key);
                h.add_u32(e.slot);
            }
            std::uint32_t v = 0;
            if (ring.pop_front(&v) == Status::Ok) h.add_u32(v);
        } else if (op < 12) {
            const std::uint32_t slot = static_cast<std::uint32_t>(rng.below(i + 1u));
            const std::uint64_t key = rng.below(1000);
            if (heap.update(slot, key) == Status::Ok) h.add_u32(heap.index_of(slot));
        } else if (op < 13) {
            const std::uint32_t slot = static_cast<std::uint32_t>(rng.below(i + 1u));
            std::uint64_t old = 0;
            if (heap.remove(slot, &old) == Status::Ok) h.add_u64(old);
        } else {
            const HelloHeap::Entry* t = heap.top();
            h.add_u32(t != nullptr ? t->slot : 0xFFFFFFFFu);
            h.add_u32(heap.size());
            h.add_u32(ring.size());
        }
    }

    // Drain: the full pop order is part of the hash.
    HelloHeap::Entry e{0, 0};
    while (heap.pop(&e) == Status::Ok) {
        h.add_u64(e.key);
        h.add_u32(e.slot);
    }
    h.add_u32(ring.size());

    *outHash = h.value();
    return Status::Ok;
}

}  // namespace surgeq
