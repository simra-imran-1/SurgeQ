// Slab (free list + generations) and IndexList (array doubly linked list).
#include <cstdint>
#include <algorithm>
#include <iterator>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "surgeq/ds/index_list.hpp"
#include "surgeq/ds/slab.hpp"
#include "surgeq/rng.hpp"
#include "test_support.hpp"

using surgeq::Status;
using surgeq::ds::Handle;
using surgeq::ds::IndexList;
using surgeq::ds::Slab;

namespace {
struct Rec {
    std::uint64_t a;
    std::uint32_t b;
};
struct SlabFix {
    std::vector<Rec> items;
    std::vector<std::uint32_t> gen, next;
    Slab<Rec> slab;
    explicit SlabFix(std::uint32_t n) : items(n), gen(n, 0), next(n) { (void)slab.init(items.data(), gen.data(), next.data(), n); }
};
struct ListFix {
    std::vector<std::uint32_t> next, prev;
    IndexList list;
    explicit ListFix(std::uint32_t n) : next(n), prev(n) { (void)list.init(next.data(), prev.data(), n); }
};
}  // namespace

TEST(slab_allocate_until_full_then_release) {
    SlabFix f(3);
    Handle h[3] = {};
    for (auto& x : h) CHECK(f.slab.allocate(&x) == Status::Ok);
    Handle extra{};
    CHECK(f.slab.allocate(&extra) == Status::Full && f.slab.full());
    CHECK(f.slab.live() == 3 && f.slab.check_invariants());
    f.slab.get(h[1])->a = 77;
    CHECK(f.slab.release(h[1]) == Status::Ok);
    CHECK(f.slab.get(h[1]) == nullptr);           // stale now
    CHECK(f.slab.release(h[1]) == Status::NotPresent);  // double free rejected
    Handle again{};
    CHECK(f.slab.allocate(&again) == Status::Ok);
    CHECK(again.index == h[1].index && again.gen != h[1].gen);  // reused slot, new generation
    CHECK(f.slab.get(again)->a == 0u);            // zeroed on allocate
    CHECK(f.slab.get(h[1]) == nullptr);           // old handle still stale
    CHECK(f.slab.check_invariants());
}

TEST(slab_invalid_handles) {
    SlabFix f(2);
    CHECK(f.slab.release(Handle{5, 1}) == Status::InvalidSlot);
    CHECK(f.slab.release(Handle{0, 1}) == Status::NotPresent);
    CHECK(f.slab.get(surgeq::ds::kInvalidHandle) == nullptr);
    Rec r[1];
    std::uint32_t g[1], n[1];
    Slab<Rec> s;
    CHECK(s.init(nullptr, g, n, 1) == Status::InvalidArgument);
    CHECK(s.init(r, g, n, 0) == Status::InvalidArgument);
}

TEST(slab_reset_invalidates_everything) {
    SlabFix f(4);
    Handle h{};
    CHECK(f.slab.allocate(&h) == Status::Ok);
    f.slab.reset();
    CHECK(f.slab.get(h) == nullptr && f.slab.live() == 0 && f.slab.check_invariants());
}

TEST(slab_randomized) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        SlabFix f(32);
        std::map<std::uint32_t, std::pair<Handle, std::uint64_t>> live;  // index -> (handle, payload)
        std::vector<Handle> dead;
        surgeq::Rng rng(seed, 0x51AB);
        for (std::uint32_t op = 0; op < 1000; ++op) {
            sqtest::set_context("seed=" + std::to_string(seed) + " op=" + std::to_string(op));
            const auto r = rng.below(4);
            if (r < 2) {
                Handle h{};
                const Status s = f.slab.allocate(&h);
                REQUIRE(s == (live.size() == 32 ? Status::Full : Status::Ok));
                if (s == Status::Ok) {
                    REQUIRE(live.count(h.index) == 0);
                    const std::uint64_t p = rng.next_u64();
                    f.slab.get(h)->a = p;
                    live[h.index] = {h, p};
                }
            } else if (r == 2 && !live.empty()) {
                auto it = live.begin();
                std::advance(it, static_cast<long>(rng.below(live.size())));
                REQUIRE(f.slab.get(it->second.first)->a == it->second.second);
                REQUIRE(f.slab.release(it->second.first) == Status::Ok);
                dead.push_back(it->second.first);
                live.erase(it);
            } else if (!dead.empty()) {
                const Handle h = dead[static_cast<std::size_t>(rng.below(dead.size()))];
                REQUIRE(f.slab.get(h) == nullptr);
                REQUIRE(f.slab.release(h) != Status::Ok);
            }
            REQUIRE(f.slab.live() == live.size());
            REQUIRE(f.slab.check_invariants());
        }
    }
}

TEST(list_basic_and_ends) {
    ListFix f(8);
    CHECK(f.list.front() == IndexList::kEnd && f.list.pop_front() == IndexList::kEnd);
    CHECK(f.list.push_back(3) == Status::Ok);  // singleton
    CHECK(f.list.front() == 3u && f.list.back() == 3u);
    CHECK(f.list.remove(3) == Status::Ok && f.list.empty() && f.list.check_invariants());
    for (std::uint32_t s : {1u, 2u, 3u}) CHECK(f.list.push_back(s) == Status::Ok);
    CHECK(f.list.push_front(0) == Status::Ok);
    CHECK(f.list.push_back(2) == Status::AlreadyPresent && f.list.push_back(8) == Status::InvalidSlot);
    CHECK(f.list.remove(0) == Status::Ok);  // first
    CHECK(f.list.remove(3) == Status::Ok);  // last
    CHECK(f.list.front() == 1u && f.list.back() == 2u && f.list.next_of(1) == 2u && f.list.prev_of(2) == 1u);
    CHECK(f.list.remove(5) == Status::NotPresent);
    CHECK(f.list.check_invariants());
    f.list.clear();
    CHECK(f.list.empty() && !f.list.contains(1) && f.list.check_invariants());
}

TEST(list_randomized_against_std_list) {
    for (std::uint32_t seed = 1; seed <= 50; ++seed) {
        ListFix f(40);
        std::list<std::uint32_t> oracle;
        surgeq::Rng rng(seed, 0x1157);
        for (std::uint32_t op = 0; op < 1000; ++op) {
            sqtest::set_context("seed=" + std::to_string(seed) + " op=" + std::to_string(op));
            const std::uint32_t s = static_cast<std::uint32_t>(rng.below(40));
            const bool present = std::find(oracle.begin(), oracle.end(), s) != oracle.end();
            switch (rng.below(4)) {
                case 0:
                    REQUIRE(f.list.push_back(s) == (present ? Status::AlreadyPresent : Status::Ok));
                    if (!present) oracle.push_back(s);
                    break;
                case 1:
                    REQUIRE(f.list.push_front(s) == (present ? Status::AlreadyPresent : Status::Ok));
                    if (!present) oracle.push_front(s);
                    break;
                case 2:
                    REQUIRE(f.list.remove(s) == (present ? Status::Ok : Status::NotPresent));
                    oracle.remove(s);
                    break;
                default: {
                    const std::uint32_t got = f.list.pop_front();
                    if (oracle.empty()) {
                        REQUIRE(got == IndexList::kEnd);
                    } else {
                        REQUIRE(got == oracle.front());
                        oracle.pop_front();
                    }
                }
            }
            REQUIRE(f.list.size() == oracle.size());
            std::uint32_t cur = f.list.front();
            for (std::uint32_t v : oracle) {
                REQUIRE(cur == v);
                cur = f.list.next_of(cur);
            }
            cur = f.list.back();  // reverse traversal
            for (auto it = oracle.rbegin(); it != oracle.rend(); ++it) {
                REQUIRE(cur == *it);
                cur = f.list.prev_of(cur);
            }
            REQUIRE(f.list.check_invariants());
        }
    }
}

TEST_MAIN()
