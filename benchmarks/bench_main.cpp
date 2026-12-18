// surgeq_bench: the indexed heap against simple alternatives on identical,
// pre-generated operations. Release build only; prints a markdown table.
// Every pair of implementations must produce the same checksum, otherwise
// the benchmark aborts (a fast wrong answer is not a result).
//
//   surgeq_bench [--max-size N] [--reps N]
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "surgeq/ds/indexed_heap.hpp"
#include "surgeq/rng.hpp"

using surgeq::Status;
using Clock = std::chrono::steady_clock;

namespace {

struct Key {
    std::uint64_t k;
};
struct KeyLess {
    static bool before(const Key& a, const Key& b) { return a.k < b.k; }
};
using Heap = surgeq::ds::IndexedHeap<Key, KeyLess>;

struct Op {
    std::uint8_t kind;  // 0 insert, 1 pop-min, 2 remove(slot), 3 update(slot)
    std::uint32_t slot;
    std::uint64_t key;
};

// Total order used by every implementation: (key, slot).
struct Item {
    std::uint64_t key;
    std::uint32_t slot;
    bool operator<(const Item& o) const { return key != o.key ? key < o.key : slot < o.slot; }
};

std::uint64_t mixin(std::uint64_t h, std::uint64_t v) { return surgeq::mix64(h ^ v); }

// ---- workloads: generated once, replayed by each implementation ----
std::vector<Op> make_dynamic(std::uint32_t n, std::uint64_t seed, bool withRemoves) {
    surgeq::Rng rng(seed, 0xBE7C);
    std::vector<Op> ops;
    std::vector<std::uint32_t> live;
    std::vector<std::uint32_t> where(n, 0xFFFFFFFFu);
    std::uint32_t next = 0;
    auto add = [&] {
        ops.push_back({0, next, rng.below(1u << 30)});
        where[next] = static_cast<std::uint32_t>(live.size());
        live.push_back(next++);
    };
    auto drop = [&](std::uint32_t s) {
        const std::uint32_t i = where[s];
        live[i] = live.back();
        where[live[i]] = i;
        live.pop_back();
        where[s] = 0xFFFFFFFFu;
    };
    while (next < n / 2) add();
    while (next < n) {
        const std::uint64_t r = rng.below(withRemoves ? 4 : 2);
        if (r == 0 || live.empty()) add();
        else if (r == 1) ops.push_back({1, 0, 0});  // pop: slot resolved at replay
        else {
            const std::uint32_t s = live[static_cast<std::size_t>(rng.below(live.size()))];
            if (r == 2) {
                ops.push_back({2, s, 0});
                drop(s);
            } else {
                ops.push_back({3, s, rng.below(1u << 30)});
            }
        }
    }
    return ops;
}

// Pops change `live` in ways only the implementation knows, so removes may
// target already-popped slots: implementations must treat that as a no-op.
std::uint64_t run_heap(const std::vector<Op>& ops, std::uint32_t n) {
    std::vector<Heap::Entry> store(n);
    std::vector<std::uint32_t> pos(n);
    Heap h;
    (void)h.init(store.data(), n, pos.data(), n);
    std::uint64_t sum = 0;
    for (const Op& o : ops) {
        switch (o.kind) {
            case 0: (void)h.push(o.slot, Key{o.key}); break;
            case 1: {
                Heap::Entry e{};
                if (h.pop(&e) == Status::Ok) sum = mixin(sum, e.key.k ^ (std::uint64_t{e.slot} << 32));
                break;
            }
            case 2: (void)h.remove(o.slot, nullptr); break;
            default: (void)h.update(o.slot, Key{o.key}); break;
        }
    }
    Heap::Entry e{};
    while (h.pop(&e) == Status::Ok) sum = mixin(sum, e.key.k ^ (std::uint64_t{e.slot} << 32));
    return sum;
}

// Sorted vector kept in descending order so pop-min is pop_back. Insert and
// remove shift elements: O(n) each.
std::uint64_t run_sorted(const std::vector<Op>& ops, std::uint32_t n) {
    std::vector<Item> v;
    v.reserve(n);
    std::vector<std::uint64_t> keyOf(n, 0);
    std::vector<std::uint8_t> in(n, 0);
    auto desc = [](const Item& a, const Item& b) { return b < a; };
    std::uint64_t sum = 0;
    for (const Op& o : ops) {
        switch (o.kind) {
            case 0: {
                const Item it{o.key, o.slot};
                v.insert(std::upper_bound(v.begin(), v.end(), it, desc), it);
                keyOf[o.slot] = o.key;
                in[o.slot] = 1;
                break;
            }
            case 1:
                if (!v.empty()) {
                    const Item it = v.back();
                    v.pop_back();
                    in[it.slot] = 0;
                    sum = mixin(sum, it.key ^ (std::uint64_t{it.slot} << 32));
                }
                break;
            case 2:
            case 3: {
                if (!in[o.slot]) break;
                const Item it{keyOf[o.slot], o.slot};
                v.erase(std::lower_bound(v.begin(), v.end(), it, desc));
                if (o.kind == 3) {
                    const Item ni{o.key, o.slot};
                    v.insert(std::upper_bound(v.begin(), v.end(), ni, desc), ni);
                    keyOf[o.slot] = o.key;
                } else {
                    in[o.slot] = 0;
                }
                break;
            }
        }
    }
    while (!v.empty()) {
        sum = mixin(sum, v.back().key ^ (std::uint64_t{v.back().slot} << 32));
        v.pop_back();
    }
    return sum;
}

std::uint64_t run_heapify_drain(const std::vector<Item>& items) {
    const std::uint32_t n = static_cast<std::uint32_t>(items.size());
    std::vector<Heap::Entry> in(n), store(n);
    std::vector<std::uint32_t> pos(n);
    for (std::uint32_t i = 0; i < n; ++i) in[i] = {Key{items[i].key}, items[i].slot};
    Heap h;
    (void)h.init(store.data(), n, pos.data(), n);
    (void)h.build(in.data(), n);
    std::uint64_t sum = 0;
    Heap::Entry e{};
    while (h.pop(&e) == Status::Ok) sum = mixin(sum, e.key.k ^ (std::uint64_t{e.slot} << 32));
    return sum;
}

std::uint64_t run_std_sort(const std::vector<Item>& items) {
    std::vector<Item> v = items;
    std::sort(v.begin(), v.end());
    std::uint64_t sum = 0;
    for (const Item& it : v) sum = mixin(sum, it.key ^ (std::uint64_t{it.slot} << 32));
    return sum;
}

struct Stats {
    double median, q1, q3;
};

Stats measure(int reps, const std::function<std::uint64_t()>& f, std::uint64_t& checksum) {
    for (int i = 0; i < 3; ++i) checksum = f();  // warm-up
    std::vector<double> ms;
    for (int i = 0; i < reps; ++i) {
        const auto t0 = Clock::now();
        const std::uint64_t c = f();
        ms.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
        if (c != checksum) {
            std::fprintf(stderr, "non-deterministic result\n");
            std::exit(1);
        }
    }
    std::sort(ms.begin(), ms.end());
    auto q = [&](double p) { return ms[static_cast<std::size_t>(p * static_cast<double>(ms.size() - 1) + 0.5)]; };
    return {q(0.5), q(0.25), q(0.75)};
}

std::string fmt(const Stats& s) {
    char b[96];
    std::snprintf(b, sizeof b, "%.3f [%.3f-%.3f]", s.median, s.q1, s.q3);
    return b;
}

}  // namespace

int main(int argc, char** argv) {
    std::uint32_t maxSize = 1000000, sortedMax = 100000;
    int reps = 10;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--max-size") maxSize = static_cast<std::uint32_t>(std::strtoul(argv[i + 1], nullptr, 10));
        else if (a == "--reps") reps = std::atoi(argv[i + 1]);
    }
    std::printf("# Data-structure benchmarks\n\nRelease build, %d timed repetitions after 3 warm-ups, median [IQR] in ms. "
                "Each row replays the same pre-generated operations in both implementations and checks both produce the same "
                "checksum of every popped (key, slot). Machine-dependent: rerun with `surgeq_bench` on your own PC.\n\n",
                reps);
    std::printf("| Workload | n | IndexedHeap (ms) | Alternative (ms) | Alternative is | Same output |\n|---|---|---|---|---|---|\n");
    for (std::uint32_t n = 1000; n <= maxSize; n *= 10) {
        for (int withRemoves = 0; withRemoves < 2; ++withRemoves) {
            const auto ops = make_dynamic(n, 42 + n, withRemoves != 0);
            std::uint64_t ch = 0, cs = 0;
            const Stats sh = measure(reps, [&] { return run_heap(ops, n); }, ch);
            std::string alt = "(skipped: O(n^2))";
            bool same = true;
            if (n <= sortedMax) {
                const Stats ss = measure(reps, [&] { return run_sorted(ops, n); }, cs);
                alt = fmt(ss);
                same = ch == cs;
            }
            std::printf("| %s | %u | %s | %s | sorted array | %s |\n",
                        withRemoves ? "insert/pop/remove/update mix" : "insert/pop mix", n, fmt(sh).c_str(), alt.c_str(),
                        n <= sortedMax ? (same ? "yes" : "**NO**") : "n/a");
            if (!same) return 1;
        }
        std::vector<Item> items(n);
        surgeq::Rng rng(7 + n, 0x50A7);
        for (std::uint32_t i = 0; i < n; ++i) items[i] = {rng.below(1u << 30), i};
        std::uint64_t ch = 0, cs = 0;
        const Stats sh = measure(reps, [&] { return run_heapify_drain(items); }, ch);
        const Stats ss = measure(reps, [&] { return run_std_sort(items); }, cs);
        std::printf("| build then extract all | %u | %s | %s | std::sort | %s |\n", n, fmt(sh).c_str(), fmt(ss).c_str(),
                    ch == cs ? "yes" : "**NO**");
        if (ch != cs) return 1;
    }
    std::printf("\nHow to read it: for small n the sorted array is competitive (shifting a few KB with memmove is cheap). As n grows "
                "each sorted-array insert/remove shifts O(n) elements while the heap does O(log n) swaps, so the gap widens "
                "roughly linearly with n. For a static set, one std::sort beats heapify + n pops: heaps pay off when the set keeps "
                "changing, which is the scheduler's case.\n");
    return 0;
}
