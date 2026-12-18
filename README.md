# SurgeQ

A deadline- and value-aware job scheduler written in C++17 with hand-written data structures, plus a WebAssembly "Policy Arena" that runs the same engine in the browser.

**Status:** engine (all 5 policies), native CLI and a 2/4-lane web Arena work and are verified on Windows CI. Simulation only; every scenario is synthetic.

## Quick start

First time on Windows? Follow **[docs/SETUP_WINDOWS.md](docs/SETUP_WINDOWS.md)**.

```bash
# native (MSYS2 UCRT64 terminal)
cmake --preset native-debug && cmake --build --preset native-debug && ctest --preset native-debug
./build/native-debug/surgeq_cli hello            # hash=257cfb80ffe03b99
```

```bat
:: WebAssembly (Command Prompt, after C:\dev\emsdk\emsdk_env.bat)
cmake --preset wasm-release && cmake --build --preset wasm-release && ctest --preset wasm-release
:: Policy Arena in the browser
cd apps\web && npm ci && npm run dev
```

```bash
./build/native-release/surgeq_cli run --preset dispatch    # compare all 5 policies on the same trace
```

Example (dispatch preset, seed 42, full mode; value = on-time value / offered value excluding duplicates and coalesced):

| Policy | Value delivered | Deadline hits |
|---|---|---|
| FIFO | 48.0% | 81.8% |
| Priority | 94.3% | 87.4% |
| EDF | 60.0% | 70.8% |
| Value density | 94.6% | 90.9% |
| SurgeQ | 96.1% | 86.2% |

One seed of one synthetic scenario: see `docs/EXPERIMENTS.md` for paired multi-seed results. SurgeQ trades some deadline hits on low-value work for value.

## Layout

```text
engine/include/surgeq/      public headers (engine: audited scalar headers only)
  ds/indexed_heap.hpp       indexed binary heap with slot -> position map
  ds/ring_buffer.hpp        fixed-capacity circular queue (both ends)
  ds/slab.hpp               free-list slab with generation-checked handles
  ds/hash_map.hpp           open addressing, linear probing, backward-shift erase
  ds/index_list.hpp         doubly linked list over slot ids (two arrays)
  ds/monotonic_window.hpp   sliding-window max (monotonic deque)
  ds/log_histogram.hpp      log-bucket latency histogram (8 sub-buckets per 2^k)
  rng.hpp hash.hpp          deterministic RNG and canonical FNV-1a hash
  c_api.h                   C ABI used by the WASM module
  sim/                      scenario + presets, trace generator v1, simulator
engine/src/                 engine sources (simulator, trace, C ABI, hello)
native/                     CLI driver (STL allowed here)
apps/web/                   React + Vite Policy Arena; the engine runs in a Worker
tests/                      tests with STL oracles; fixtures/ holds golden hashes
tools/wasm-hello/           browser page + Node script for the WASM hello check
scripts/                    include audit, build helpers
docs/                       Windows setup, decisions record
```



## Rules the build enforces

- **No STL containers or algorithms in `engine/`.** Allowed headers: `<cstdint> <cstddef> <cstring> <type_traits> <limits> <new>` (and `<stdint.h>` in the C header). The `engine_include_audit` test fails otherwise.
- **No exceptions or RTTI in the engine** (`-fno-exceptions -fno-rtti`); operations return `surgeq::Status`.
- **Bit-identical results** native vs WASM: unsigned 64-bit RNG, explicit little-endian hashing, no floating point in anything hashed, no `-ffast-math`. `hello_parity` checks every build against `tests/fixtures/hello_golden.txt`.
- Strict warnings: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`. Configure with `-DSURGEQ_WERROR=ON` to make them errors (the week 1 code builds clean with it).

## Structures so far

| Structure | Operations | Cost | Tests |
|---|---|---|---|
| `IndexedHeap<Key, Less>` | push, pop, top, remove(slot), update(slot), build (heapify), contains | O(log n); top/contains O(1); build O(n) | 12 edge cases + 50 seeds x 1,000 random ops vs `std::set`, heapify vs sort; invariants checked after every op |
| `RingBuffer<T>` | push/pop at both ends, at(i), front/back | O(1) | 5 edge cases (capacity 1, wraparound, front wrap) + 50 seeds x 1,000 ops vs `std::deque` |
| `Slab<T>` | allocate, release, get(handle) with generation check | O(1) | exhaustion, double free, stale handles, reset + 50 x 1,000 random |
| `HashMap<K,V>` / `HashSet<K>` | insert, assign, find, erase (backward shift, no tombstones) | expected O(1) at load <= 3/4 | forced collisions with wraparound, composite keys, full table + 50 x 1,000 vs `std::unordered_map` (good and bad hash) |
| `IndexList` | push front/back, remove(slot), pop_front, next/prev | O(1) | singleton/first/last/middle + 50 x 1,000 vs `std::list`, forward and reverse walk |
| `MonotonicMaxWindow` | add(time, value), expire, max | amortised O(1) | equal times/values, overflow flag + 50 x 1,000 vs naive window scan |
| `LogHistogram` | add, percentile, merge | O(1) add, O(buckets) percentile | every bucket edge round-trips; p50/p95/p99 within one bucket of exact on 50 seeds; merge |

Ties in the heap are broken by slot id, so pop order is a total order and never depends on insertion history. Removing an arbitrary element moves the last element into the hole and sifts it **up or down** as needed; there's a test that fails if only sift-down is done.

## Docs

- [docs/SETUP_WINDOWS.md](docs/SETUP_WINDOWS.md): toolchain install, build, troubleshooting
- [docs/DECISIONS.md](docs/DECISIONS.md): settled decisions that override the implementation plan, including pseudocode fixes
- [docs/ABI.md](docs/ABI.md): the C ABI and frame layout used by the browser
- [docs/EXPERIMENTS.md](docs/EXPERIMENTS.md): 30-seed paired results, ablations, estimate sensitivity, aging
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md): indexed heap vs sorted array and std::sort
- [docs/COURSE.md](docs/COURSE.md): structure map, complexity, viva answers, report commands
- [docs/VIDEO.md](docs/VIDEO.md): 3-minute video storyboard
- [docs/DEPLOY.md](docs/DEPLOY.md): building and publishing the static site
