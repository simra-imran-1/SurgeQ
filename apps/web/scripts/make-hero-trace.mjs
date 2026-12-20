// Records a short trace of the real engine for the home page's live hero:
// the default dispatch scenario (seed 42), FIFO vs SurgeQ, sampled every
// 250 ms of virtual time. Run after the WASM build: npm run hero-trace
import { writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const { default: createSurgeQ } = await import(pathToFileURL(resolve(here, '../public/wasm/surgeq.mjs')).href);
const mod = await createSurgeQ();

const POLICIES = [0, 4];
const STEP = 250;
const QUEUE_SHOWN = 22;
const FRAME_WORDS = 16384;

const sc = mod._sq_scenario_new(0);
const scratch = mod._sq_alloc(16);
mod.HEAPU32.set(POLICIES, scratch >>> 2);
const run = mod._sq_run_new(sc, scratch, POLICIES.length);
const out = mod._sq_alloc(FRAME_WORDS * 4);
const horizon = mod._sq_run_horizon(run);

const lanes = POLICIES.map(() => []);
for (let t = 0; t <= horizon; t += STEP) {
  mod._sq_run_step_to(run, t);
  for (let lane = 0; lane < POLICIES.length; lane++) {
    mod._sq_run_frame(run, lane, out, FRAME_WORDS);
    const w = mod.HEAPU32.slice(out >>> 2, (out >>> 2) + FRAME_WORDS);
    const workers = w[9], classCount = w[10];
    let i = 48;
    const busy = [];
    for (let k = 0; k < workers; k++, i += 6) busy.push((w[i] & 1) ? w[i + 2] : (w[i] & 2) ? -1 : -2);
    i += classCount * 8;
    const q = w[i++];
    const queue = [];
    for (let k = 0; k < q && k < QUEUE_SHOWN; k++) queue.push([w[i + 2 * k], w[i + 2 * k + 1] & 0xff]);
    // v: value delivered (per mille), d: ready + retrying, w: worker class or -1 idle / -2 off, q: [id, class]
    lanes[lane].push({ v: w[22] > 0 || w[21] > 0 ? Math.round(w[12] / 1000) : -1, d: w[5] + w[8], w: busy, q: queue });
  }
}
const get = (field, index) => { mod._sq_scenario_get(sc, field, index, scratch, scratch + 4); return mod.HEAPU32[scratch >>> 2]; };
const classCount = get(7, 0);
const classes = [];
for (let c = 0; c < classCount; c++) classes.push({ name: mod.UTF8ToString(mod._sq_scenario_get_name(sc, c)), flags: get(32, c), value: get(33, c) });
const data = { classes, policies: ['FIFO', 'SurgeQ'], stepMs: STEP, horizonMs: horizon, queueCapacity: 64, lanes };
writeFileSync(resolve(here, '../src/home/heroTrace.json'), JSON.stringify(data));
console.log(`hero trace: ${lanes[0].length} samples, final ${lanes[0].at(-1).v / 10}% / ${lanes[1].at(-1).v / 10}%`);
