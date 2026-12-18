# Data-structure benchmarks

Release build, 10 timed repetitions after 3 warm-ups, median [IQR] in ms. Each row replays the same pre-generated operations in both implementations and checks both produce the same checksum of every popped (key, slot). Machine-dependent: rerun with `surgeq_bench` on your own PC.

| Workload | n | IndexedHeap (ms) | Alternative (ms) | Alternative is | Same output |
|---|---|---|---|---|---|
| insert/pop mix | 1000 | 0.051 [0.048-0.053] | 0.059 [0.056-0.060] | sorted array | yes |
| insert/pop/remove/update mix | 1000 | 0.045 [0.044-0.047] | 0.141 [0.136-0.142] | sorted array | yes |
| build then extract all | 1000 | 0.058 [0.056-0.060] | 0.025 [0.019-0.029] | std::sort | yes |
| insert/pop mix | 10000 | 0.940 [0.917-0.986] | 4.032 [4.018-4.034] | sorted array | yes |
| insert/pop/remove/update mix | 10000 | 0.809 [0.802-0.818] | 4.348 [4.330-4.373] | sorted array | yes |
| build then extract all | 10000 | 0.773 [0.768-0.775] | 0.469 [0.456-0.478] | std::sort | yes |
| insert/pop mix | 100000 | 10.368 [10.325-10.443] | 442.490 [439.228-468.696] | sorted array | yes |
| insert/pop/remove/update mix | 100000 | 14.722 [14.383-14.857] | 789.585 [769.583-793.104] | sorted array | yes |
| build then extract all | 100000 | 14.787 [13.664-15.029] | 5.877 [5.870-5.883] | std::sort | yes |
| insert/pop mix | 1000000 | 244.674 [190.516-322.812] | (skipped: O(n^2)) | sorted array | n/a |
| insert/pop/remove/update mix | 1000000 | 203.735 [161.761-214.764] | (skipped: O(n^2)) | sorted array | n/a |
| build then extract all | 1000000 | 232.050 [211.184-247.746] | 80.957 [80.601-81.596] | std::sort | yes |

How to read it: for small n the sorted array is competitive (shifting a few KB with memmove is cheap). As n grows each sorted-array insert/remove shifts O(n) elements while the heap does O(log n) swaps, so the gap widens roughly linearly with n. For a static set, one std::sort beats heapify + n pops: heaps pay off when the set keeps changing, which is the scheduler's case.

The numbers above were measured on a Linux x86-64 cloud container (g++ 13, -O3), not the Windows reference laptop. Re-run on Windows (MSYS2 UCRT64): `./build/native-release/surgeq_bench > docs/BENCHMARKS.md` (about 30 s).
