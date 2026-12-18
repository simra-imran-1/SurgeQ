// Indexed heap: hand-written edge cases plus randomized comparison against an
// STL oracle (std::set ordered the same way: key, then slot).
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "surgeq/ds/indexed_heap.hpp"
#include "surgeq/rng.hpp"
#include "test_support.hpp"

using surgeq::Status;
using surgeq::ds::IndexedHeap;
using surgeq::ds::MaxFirst;
using surgeq::ds::MinFirst;

namespace {

template <typename Key, typename Less>
struct Fixture {
    using Heap = IndexedHeap<Key, Less>;
    std::vector<typename Heap::Entry> heapStore;
    std::vector<std::uint32_t> posStore;
    Heap heap;
    Fixture(std::uint32_t capacity, std::uint32_t slotLimit) : heapStore(capacity), posStore(slotLimit) {
        (void)heap.init(heapStore.data(), capacity, posStore.data(), slotLimit);
    }
};

using MinHeap = Fixture<std::uint64_t, MinFirst<std::uint64_t>>;
using MaxHeap = Fixture<std::int64_t, MaxFirst<std::int64_t>>;

// A composite key shaped like the EDF key: deadline, then arrival time.
struct EdfKey {
    std::int64_t deadline;
    std::int64_t arrival;
};
struct EdfLess {
    static bool before(const EdfKey& a, const EdfKey& b) {
        if (a.deadline != b.deadline) return a.deadline < b.deadline;
        return a.arrival < b.arrival;
    }
};

}  // namespace

TEST(init_rejects_bad_arguments) {
    IndexedHeap<std::uint64_t, MinFirst<std::uint64_t>> h;
    IndexedHeap<std::uint64_t, MinFirst<std::uint64_t>>::Entry e[4];
    std::uint32_t pos[4];
    CHECK(h.init(nullptr, 4, pos, 4) == Status::InvalidArgument);
    CHECK(h.init(e, 4, nullptr, 4) == Status::InvalidArgument);
    CHECK(h.init(e, 0, pos, 4) == Status::InvalidArgument);
    CHECK(h.init(e, 4, pos, 0) == Status::InvalidArgument);
    CHECK(h.init(e, 4, pos, 4) == Status::Ok);
    CHECK(h.empty() && h.check_invariants());
}

TEST(empty_heap_operations) {
    MinHeap f(4, 4);
    CHECK(f.heap.top() == nullptr);
    CHECK(f.heap.pop(nullptr) == Status::Empty);
    CHECK(f.heap.remove(0, nullptr) == Status::NotPresent);
    CHECK(f.heap.update(0, 5) == Status::NotPresent);
    CHECK(f.heap.remove(4, nullptr) == Status::InvalidSlot);
    CHECK(!f.heap.contains(0) && !f.heap.contains(99));
    CHECK(f.heap.key_of(0) == nullptr);
}

TEST(capacity_one) {
    MinHeap f(1, 3);
    CHECK(f.heap.push(2, 10) == Status::Ok);
    CHECK(f.heap.push(1, 5) == Status::Full);
    CHECK(f.heap.size() == 1 && f.heap.full());
    CHECK(f.heap.top()->slot == 2u);
    CHECK(f.heap.update(2, 1) == Status::Ok && *f.heap.key_of(2) == 1u);
    MinHeap::Heap::Entry e{};
    CHECK(f.heap.pop(&e) == Status::Ok && e.slot == 2u && e.key == 1u);
    CHECK(f.heap.empty() && f.heap.check_invariants());
}

TEST(push_rejects_duplicates_and_bad_slots) {
    MinHeap f(8, 4);
    CHECK(f.heap.push(0, 3) == Status::Ok);
    CHECK(f.heap.push(0, 1) == Status::AlreadyPresent);
    CHECK(f.heap.push(4, 1) == Status::InvalidSlot);
    CHECK(f.heap.push(0xFFFFFFFFu, 1) == Status::InvalidSlot);
    CHECK(f.heap.size() == 1 && *f.heap.key_of(0) == 3u);
    CHECK(f.heap.check_invariants());
}

TEST(pop_order_min_and_tie_break_by_slot) {
    MinHeap f(16, 16);
    const std::uint64_t keys[] = {5, 3, 5, 1, 3, 9, 1, 5};
    for (std::uint32_t s = 0; s < 8; ++s) CHECK(f.heap.push(s, keys[s]) == Status::Ok);
    // Expected: (1,3) (1,6) (3,1) (3,4) (5,0) (5,2) (5,7) (9,5)
    const std::uint32_t expectSlots[] = {3, 6, 1, 4, 0, 2, 7, 5};
    for (std::uint32_t k = 0; k < 8; ++k) {
        MinHeap::Heap::Entry e{};
        CHECK(f.heap.pop(&e) == Status::Ok);
        CHECK(e.slot == expectSlots[k]);
        CHECK(f.heap.check_invariants());
    }
}

TEST(max_heap_order) {
    MaxHeap f(8, 8);
    const std::int64_t keys[] = {-4, 7, 0, 7, 2};
    for (std::uint32_t s = 0; s < 5; ++s) CHECK(f.heap.push(s, keys[s]) == Status::Ok);
    const std::uint32_t expectSlots[] = {1, 3, 4, 2, 0};
    for (std::uint32_t k = 0; k < 5; ++k) {
        MaxHeap::Heap::Entry e{};
        CHECK(f.heap.pop(&e) == Status::Ok && e.slot == expectSlots[k]);
    }
}

TEST(composite_edf_key) {
    Fixture<EdfKey, EdfLess> f(8, 8);
    CHECK(f.heap.push(0, EdfKey{100, 5}) == Status::Ok);
    CHECK(f.heap.push(1, EdfKey{90, 7}) == Status::Ok);
    CHECK(f.heap.push(2, EdfKey{90, 6}) == Status::Ok);
    CHECK(f.heap.push(3, EdfKey{90, 6}) == Status::Ok);  // full tie -> slot
    const std::uint32_t expectSlots[] = {2, 3, 1, 0};
    for (std::uint32_t k = 0; k < 4; ++k) {
        decltype(f)::Heap::Entry e{};
        CHECK(f.heap.pop(&e) == Status::Ok && e.slot == expectSlots[k]);
    }
}

TEST(remove_root_last_and_middle) {
    MinHeap f(16, 16);
    for (std::uint32_t s = 0; s < 10; ++s) CHECK(f.heap.push(s, 100 - s * 7) == Status::Ok);
    std::uint64_t k = 0;
    const std::uint32_t root = f.heap.top()->slot;
    CHECK(f.heap.remove(root, &k) == Status::Ok && k == 100 - root * 7u);
    CHECK(f.heap.check_invariants());
    const std::uint32_t last = f.heap.entries()[f.heap.size() - 1].slot;
    CHECK(f.heap.remove(last, nullptr) == Status::Ok && f.heap.check_invariants());
    CHECK(f.heap.remove(4, nullptr) == Status::Ok && f.heap.check_invariants());
    CHECK(f.heap.remove(4, nullptr) == Status::NotPresent);
    CHECK(f.heap.size() == 7);
}

// The classic bug: removing a node and replacing it with the last element,
// then only sifting DOWN. Here the moved element must go UP.
TEST(remove_requires_sift_up) {
    MinHeap f(16, 16);
    // Layout after pushes (min-heap):        0
    //                                    50      1
    //                                  60  70   2  3
    const std::uint64_t keys[] = {0, 50, 1, 60, 70, 2, 3};
    for (std::uint32_t s = 0; s < 7; ++s) CHECK(f.heap.push(s, keys[s]) == Status::Ok);
    CHECK(f.heap.index_of(3) == 3u);  // key 60 sits under key 50
    // Removing key 60 moves the LAST element (key 3, from the right subtree)
    // into index 3, under key 50. It must sift UP past 50.
    CHECK(f.heap.remove(3, nullptr) == Status::Ok);
    CHECK(f.heap.check_invariants());
    CHECK(f.heap.entries()[1].key == 3u);
}

TEST(update_both_directions) {
    MinHeap f(16, 16);
    for (std::uint32_t s = 0; s < 12; ++s) CHECK(f.heap.push(s, 10 * (s + 1)) == Status::Ok);
    CHECK(f.heap.update(11, 1) == Status::Ok && f.heap.top()->slot == 11u);
    CHECK(f.heap.update(11, 1000) == Status::Ok && f.heap.top()->slot == 0u);
    CHECK(f.heap.update(5, 60) == Status::Ok);  // unchanged key
    CHECK(f.heap.check_invariants());
    CHECK(f.heap.update(12, 1) == Status::NotPresent);
}

TEST(build_heapify_and_rejects) {
    MinHeap f(8, 8);
    std::vector<MinHeap::Heap::Entry> in = {{9, 0}, {4, 1}, {7, 2}, {1, 3}, {4, 4}, {8, 5}};
    CHECK(f.heap.build(in.data(), static_cast<std::uint32_t>(in.size())) == Status::Ok);
    CHECK(f.heap.check_invariants() && f.heap.size() == 6);
    CHECK(f.heap.top()->slot == 3u);
    std::vector<MinHeap::Heap::Entry> dup = {{1, 0}, {2, 0}};
    CHECK(f.heap.build(dup.data(), 2) == Status::AlreadyPresent);
    CHECK(f.heap.empty() && f.heap.check_invariants());
    std::vector<MinHeap::Heap::Entry> bad = {{1, 9}};
    CHECK(f.heap.build(bad.data(), 1) == Status::InvalidSlot);
    std::vector<MinHeap::Heap::Entry> big(9);
    CHECK(f.heap.build(big.data(), 9) == Status::Full);
    CHECK(f.heap.build(nullptr, 0) == Status::Ok && f.heap.empty());
}

TEST(clear_resets_membership) {
    MinHeap f(8, 8);
    for (std::uint32_t s = 0; s < 8; ++s) CHECK(f.heap.push(s, s) == Status::Ok);
    f.heap.clear();
    CHECK(f.heap.empty() && f.heap.check_invariants());
    for (std::uint32_t s = 0; s < 8; ++s) CHECK(!f.heap.contains(s));
    CHECK(f.heap.push(3, 1) == Status::Ok);
}

// 50 seeds x 1,000 random operations against std::set<(key, slot)>.
// capacity < slotLimit on purpose, so Full is exercised.
TEST(randomized_against_oracle) {
    constexpr std::uint32_t kSeeds = 50, kOps = 1000, kCap = 64, kSlots = 96;
    for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
        MinHeap f(kCap, kSlots);
        std::set<std::pair<std::uint64_t, std::uint32_t>> oracle;
        std::vector<std::uint64_t> keyOf(kSlots, 0);
        std::vector<bool> in(kSlots, false);
        surgeq::Rng rng(seed, 0xABCD);
        for (std::uint32_t op = 0; op < kOps; ++op) {
            sqtest::set_context("seed=" + std::to_string(seed) + " op=" + std::to_string(op));
            const std::uint32_t slot = static_cast<std::uint32_t>(rng.below(kSlots + 2));  // includes invalid
            const std::uint64_t key = rng.below(40);
            switch (rng.below(6)) {
                case 0:
                case 1: {  // push
                    const Status s = f.heap.push(slot, key);
                    Status want = Status::Ok;
                    if (slot >= kSlots) want = Status::InvalidSlot;
                    else if (in[slot]) want = Status::AlreadyPresent;
                    else if (oracle.size() == kCap) want = Status::Full;
                    REQUIRE(s == want);
                    if (want == Status::Ok) {
                        oracle.insert({key, slot});
                        keyOf[slot] = key;
                        in[slot] = true;
                    }
                    break;
                }
                case 2: {  // pop
                    MinHeap::Heap::Entry e{};
                    const Status s = f.heap.pop(&e);
                    if (oracle.empty()) {
                        REQUIRE(s == Status::Empty);
                    } else {
                        REQUIRE(s == Status::Ok);
                        REQUIRE(e.key == oracle.begin()->first && e.slot == oracle.begin()->second);
                        in[e.slot] = false;
                        oracle.erase(oracle.begin());
                    }
                    break;
                }
                case 3: {  // remove
                    std::uint64_t k = 0;
                    const Status s = f.heap.remove(slot, &k);
                    if (slot >= kSlots) {
                        REQUIRE(s == Status::InvalidSlot);
                    } else if (!in[slot]) {
                        REQUIRE(s == Status::NotPresent);
                    } else {
                        REQUIRE(s == Status::Ok && k == keyOf[slot]);
                        oracle.erase({keyOf[slot], slot});
                        in[slot] = false;
                    }
                    break;
                }
                case 4: {  // update
                    const Status s = f.heap.update(slot, key);
                    if (slot >= kSlots) {
                        REQUIRE(s == Status::InvalidSlot);
                    } else if (!in[slot]) {
                        REQUIRE(s == Status::NotPresent);
                    } else {
                        REQUIRE(s == Status::Ok);
                        oracle.erase({keyOf[slot], slot});
                        oracle.insert({key, slot});
                        keyOf[slot] = key;
                    }
                    break;
                }
                default: {  // peek
                    const auto* t = f.heap.top();
                    if (oracle.empty()) {
                        REQUIRE(t == nullptr);
                    } else {
                        REQUIRE(t != nullptr && t->key == oracle.begin()->first && t->slot == oracle.begin()->second);
                    }
                }
            }
            REQUIRE(f.heap.size() == oracle.size());
            REQUIRE(f.heap.check_invariants());
        }
        // Drain must reproduce the oracle's full order.
        for (const auto& want : oracle) {
            MinHeap::Heap::Entry e{};
            REQUIRE(f.heap.pop(&e) == Status::Ok && e.key == want.first && e.slot == want.second);
        }
        REQUIRE(f.heap.empty());
    }
}

// Heapify then drain must equal sorting the same input.
TEST(randomized_build_matches_sort) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        sqtest::set_context("seed=" + std::to_string(seed));
        surgeq::Rng rng(seed, 0xB111D);
        const std::uint32_t n = static_cast<std::uint32_t>(rng.below(200));
        MinHeap f(256, 256);
        std::vector<MinHeap::Heap::Entry> in;
        std::set<std::pair<std::uint64_t, std::uint32_t>> oracle;
        for (std::uint32_t s = 0; s < n; ++s) {
            const std::uint64_t k = rng.below(30);
            in.push_back({k, s});
            oracle.insert({k, s});
        }
        REQUIRE(f.heap.build(in.data(), n) == Status::Ok);
        REQUIRE(f.heap.check_invariants());
        for (const auto& want : oracle) {
            MinHeap::Heap::Entry e{};
            REQUIRE(f.heap.pop(&e) == Status::Ok && e.key == want.first && e.slot == want.second);
        }
    }
}

TEST_MAIN()
