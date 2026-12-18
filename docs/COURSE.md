# DSA course notes

Where each data structure lives, what it is used for, its invariants and costs, and model answers for the viva. Paths are clickable on GitHub.

## Structures

| Structure | File | Used for | Invariant | Cost |
|---|---|---|---|---|
| Indexed binary heap | `engine/include/surgeq/ds/indexed_heap.hpp` | Ready queues per policy, deadline index (expiry + EDF), SurgeQ urgent lane, promotion timers, predicted-expiry index, eviction victim index, global event queue | parent before children; `pos[heap[i].slot] == i` | push/pop/remove/update O(log n), top O(1), build O(n) |
| Ring buffer | `ds/ring_buffer.hpp` | FIFO order (lazy deletion), dedupe window order, recent-event log, monotonic window storage | `0 <= size <= capacity`, `head < capacity` | O(1) both ends |
| Slab + free list + generations | `ds/slab.hpp` | Job records, event records; handles `(index, generation)` so stale timers never touch a reused slot | free list + live count = capacity, no cycles | O(1) |
| Open-addressing hash map/set | `ds/hash_map.hpp` | Coalescing key → queued job; dedupe set of recent ids | every entry reachable from its home bucket without crossing an empty one; no duplicates | expected O(1) at load ≤ 3/4 |
| Array doubly linked list | `ds/index_list.hpp` | Protected pending buffer (FIFO, O(1) removal on timeout) | next/prev agree; head.prev = tail.next = end | O(1) link/unlink |
| Monotonic deque | `ds/monotonic_window.hpp` | Max queue depth over the last second | times increasing, values strictly decreasing | amortised O(1) |
| Log-bucket histogram | `ds/log_histogram.hpp` | Latency p50/p95/p99 in 4 KB | counts sum to sample count | O(1) add, O(buckets) percentile |

One job record is shared by several heaps at once (selection, deadline, urgent, promotion, predicted expiry, victim). Every ready-set change goes through `add_ready` / `remove_ready` / `promote` in `engine/src/sim/simulator.cpp`, so all indexes stay consistent. Conservation (every offered job is in exactly one terminal outcome or one in-flight state) is checked after every timestamp in debug builds.

## Policies and complexity

Per dispatch: select O(1) (heap top) + remove O(log n) from each index the job is in (at most 6). Per arrival: dedupe O(1) expected, coalescing O(1) expected + O(log n) removal, eviction O(log n), insert into ≤ 6 heaps O(log n). Expiry/promotion: O(log n) per expired or promoted job; the next due time is read from heap tops in O(1), so there are no per-job timers.

Aging: SurgeQ ranks by `K = rho − alpha × arrival` with `rho = value × 65536 / estimate`. Since every job's effective priority grows by the same `alpha × t`, the order inside the heap never changes over time, so no O(n) re-keying is needed (docs/DECISIONS.md D3).

## Commands for the report (reproducibility appendix)

```bash
./build/native-release/surgeq_cli run --preset dispatch --seed 42              # all policies, one trace
./build/native-release/surgeq_cli run --preset dispatch --policy surgeq --classes
./build/native-release/surgeq_cli run --preset checkout --load 2000 --selection-only
./build/native-release/surgeq_cli experiment --seeds 30 > docs/EXPERIMENTS.md
./build/native-release/surgeq_bench > docs/BENCHMARKS.md
./build/native-release/surgeq_cli stress --arrivals 1000000
ctest --preset native-debug                                                    # all tests incl. parity
```

## Viva: model answers

- **Heap invariant?** Every parent comes out before its children. The indexed version also keeps `pos[slot]` = the slot's array index, which is what makes remove(slot) and update(slot) O(log n).
- **Why remove needs sift up *or* down?** The last element moved into the hole came from another subtree; it can be smaller than the hole's parent. `tests/test_indexed_heap.cpp: remove_requires_sift_up` fails if only sift-down is done.
- **Why not sort at every dispatch?** Sorting is O(n log n) each time; the queue changes on every arrival and dispatch. Heap top is O(1), updates O(log n). `docs/BENCHMARKS.md` shows both sides: sorting wins for a static set, the heap wins for a changing one.
- **Why several heaps?** Different questions need different orders: who to serve (density/K), who expires next (deadline), who becomes urgent next (promotion time), who to evict (lowest K). They share one job record each.
- **Is the hash map O(1)?** Expected O(1) at bounded load; worst case O(n) when many keys collide (`tests/test_hash_map.cpp` forces that with a bad hash). Deletion uses backward shift, so no tombstones pile up.
- **Why no Bloom filter?** Exact dedupe over a bounded window is cheap enough, and false positives would silently drop real work.
- **Why a ring buffer?** Head/tail arithmetic: push and pop never shift elements.
- **Why a linked list for pending?** A timed-out job is removed from the middle in O(1) given its slot; a ring could not do that.
- **Why not the deque for p99?** It only keeps candidates for the maximum; percentiles need the distribution, which the histogram keeps approximately.
- **Is aging fair?** It helps old jobs compete with new ones (paperwork on time 51% → 59% in docs/EXPERIMENTS.md) but does not remove starvation under sustained overload.
- **How is it deterministic?** Counter-based integer RNG keyed by (seed, field, job, attempt), explicit tie-breaks, fixed event phases, no floating point in decisions. Golden CSVs are identical in native and WASM builds, checked on every build.
- **Is SurgeQ always best?** No. At light load it ties; with the plan's original protected-job rule it lost 12 pp on checkout at x2.0 (D12). Experiments report losses too.
- **Can it replace RabbitMQ/Kafka?** No. It is a policy lab and a scheduling component, not a broker: no persistence, network or concurrency.
