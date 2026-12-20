# 3-minute video storyboard

1080p, 30 fps, MP4/H.264, narration recorded separately (the app has no audio). Browser zoom 100-110%, Windows scaling 100-125%, notifications off, no personal paths visible. Use the default scenario (dispatch, seed 42) so the numbers match docs/EXPERIMENTS.md and the CLI.

| Time | On screen | Say (roughly) |
|---|---|---|
| 0:00-0:15 | Home page, then **Open the simulator**. | "Every system gets overloaded. SurgeQ lets you decide in advance what survives. This is a simulation with synthetic data." |
| 0:15-0:35 | **Settings**: show workers, queue, seed. Close. | "Three kinds of work with different value and deadlines. Both lanes get exactly the same arrivals: same seed, same trace." |
| 0:35-1:10 | Play at 2x. At ~15 s the surge band starts; queues fill. Press **Surge** once more around 32 s. | "FIFO serves in arrival order. SurgeQ serves urgent dispatches first, then the best value per millisecond, and evicts low-value work when full." Point at the value-gap number. |
| 1:10-1:40 | Set speed to 0.1x with **Explain** on: read one caption per lane aloud. Pause. Click a red-circle job in FIFO's queue or the event feed: inspector shows it expired under FIFO, on time under SurgeQ. Drag the timeline back 5 s and forward (re-run). | "Same job, two fates. Scrubbing back re-runs the engine from zero: same result every time." |
| 1:40-2:05 | Heap X-ray on SurgeQ: root, urgent lane. | "This is the real heap array from the C++ engine, not a drawing of a sorted list." |
| 2:05-2:25 | Switch preset to Checkout (protected payments) or Alert storm (duplicates). Press the jump-to-end button (⏭). | "Payments are protected: never shed for space. Duplicate alerts are merged." |
| 2:25-2:45 | Terminal: `surgeq_cli run --preset dispatch` then `ctest`. Show docs/EXPERIMENTS.md table briefly. | "Same C++ engine natively and in WebAssembly, bit-identical. 30-seed experiments, including where SurgeQ does not win." |
| 2:45-3:00 | Arena with share link / repo URL. | "An overload-policy lab and an embeddable C++ scheduler, not a message broker." |

Checklist before recording: rebuild WASM and web (`npm run build && npm run smoke`), record clips separately, keep the raw clips, export one MP4 and watch it start to end.
