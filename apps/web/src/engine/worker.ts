/// <reference lib="webworker" />
// Owns the WebAssembly engine. The UI never computes a scheduling decision or
// a metric itself: it only asks this Worker to advance virtual time and reads
// back frames. Seeking backwards re-runs from t = 0 (docs/DECISIONS.md D2).
import { ABI_VERSION, Field, parseFrame, parseJob, parseSeries } from './abi';
import type { ClassInfo, SeriesPoint } from './abi';
import type { FromWorker, ScenarioInfo, ScenarioSpec, ToWorker } from './protocol';

interface SurgeQModule {
  HEAPU32: Uint32Array;
  HEAPU8: Uint8Array;
  UTF8ToString(ptr: number): string;
  _sq_abi_version(): number;
  _sq_scenario_new(preset: number): number;
  _sq_scenario_destroy(h: number): number;
  _sq_scenario_set(h: number, field: number, index: number, lo: number, hi: number): number;
  _sq_scenario_get(h: number, field: number, index: number, loPtr: number, hiPtr: number): number;
  _sq_scenario_get_name(h: number, cls: number): number;
  _sq_scenario_validate(h: number): number;
  _sq_scenario_expected_arrivals(h: number): number;
  _sq_last_error_field(): number;
  _sq_last_error_message(): number;
  _sq_last_error_index(): number;
  _sq_run_new(scenario: number, policiesPtr: number, count: number): number;
  _sq_run_destroy(run: number): number;
  _sq_run_step_to(run: number, t: number): number;
  _sq_run_now(run: number): number;
  _sq_run_horizon(run: number): number;
  _sq_run_trace_size(run: number): number;
  _sq_run_trace_hash(run: number, loPtr: number, hiPtr: number): number;
  _sq_run_result_hash(run: number, lane: number, loPtr: number, hiPtr: number): number;
  _sq_run_frame(run: number, lane: number, out: number, cap: number): number;
  _sq_run_series(run: number, lane: number, from: number, out: number, max: number): number;
  _sq_run_job(run: number, lane: number, id: number, out: number, cap: number): number;
  _sq_alloc(bytes: number): number;
  _sq_free(ptr: number): void;
}

const FRAME_WORDS = 16384;
const SERIES_MAX = 40000;

let mod: SurgeQModule;
let scratch = 0; // bridge buffer in WASM memory
let scratchWords = 0;
let scenario = 0;
let run = 0;
let currentRunId = -1;
let policies: number[] = [];
let seriesSent: number[] = [];

const post = (m: FromWorker) => (self as unknown as Worker).postMessage(m);

function hex64(lo: number, hi: number): string {
  return (hi >>> 0).toString(16).padStart(8, '0') + (lo >>> 0).toString(16).padStart(8, '0');
}

function words(ptr: number, n: number): Uint32Array {
  // Always read through the current HEAPU32 (never cache a view).
  return mod.HEAPU32.slice(ptr >>> 2, (ptr >>> 2) + n);
}

function get(field: number, index = 0): number {
  mod._sq_scenario_get(scenario, field, index, scratch, scratch + 4);
  const [lo, hi] = words(scratch, 2);
  return lo + hi * 2 ** 32;
}

function setU64(field: number, index: number, value: number) {
  const v = Math.max(0, Math.floor(value));
  const lo = v % 2 ** 32;
  const hi = Math.floor(v / 2 ** 32);
  return mod._sq_scenario_set(scenario, field, index, lo, hi);
}

function buildRun(): number {
  if (run) mod._sq_run_destroy(run);
  mod.HEAPU32.set(policies, scratch >>> 2);
  run = mod._sq_run_new(scenario, scratch, policies.length);
  seriesSent = policies.map(() => 0);
  return run;
}

function describe(): ScenarioInfo {
  const classCount = get(Field.CLASS_COUNT);
  const classes: ClassInfo[] = [];
  for (let c = 0; c < classCount; c++) {
    classes.push({
      name: mod.UTF8ToString(mod._sq_scenario_get_name(scenario, c)),
      flags: get(Field.CLASS_FLAGS, c),
      value: get(Field.CLASS_VALUE, c),
      deadlineMs: get(Field.CLASS_DEADLINE_MS, c),
      serviceMinMs: get(Field.CLASS_SERVICE_MIN_MS, c),
      serviceMaxMs: get(Field.CLASS_SERVICE_MAX_MS, c),
      ratePerSec: get(Field.CLASS_RATE_MILLI, c) / 1000,
      priority: get(Field.CLASS_PRIORITY, c),
    });
  }
  const phases = [];
  for (let p = 0; p < get(Field.PHASE_COUNT); p++) {
    phases.push({ startMs: get(Field.PHASE_START_MS, p), endMs: get(Field.PHASE_END_MS, p), multiplier: get(Field.PHASE_MULTIPLIER_PERMILLE, p) / 1000 });
  }
  const capacityEvents = [];
  for (let e = 0; e < get(Field.CAPACITY_EVENT_COUNT); e++) {
    capacityEvents.push({ atMs: get(Field.EVENT_AT_MS, e), workers: get(Field.EVENT_WORKERS, e) });
  }
  mod._sq_run_trace_hash(run, scratch, scratch + 4);
  const [lo, hi] = words(scratch, 2);
  mod._sq_scenario_get(scenario, Field.SEED, 0, scratch, scratch + 4);
  const [slo, shi] = words(scratch, 2);
  return {
    horizonMs: mod._sq_run_horizon(run),
    traceSize: mod._sq_run_trace_size(run),
    traceHash: hex64(lo, hi),
    workers: get(Field.WORKERS),
    queueCapacity: get(Field.QUEUE_CAPACITY),
    seed: (BigInt(shi) * 2n ** 32n + BigInt(slo)).toString(),
    expectedArrivals: mod._sq_scenario_expected_arrivals(scenario),
    classes, phases, capacityEvents,
    fullMode: get(Field.FULL_MODE) === 1,
    alpha: get(Field.ALPHA),
    urgencyWindowMs: get(Field.URGENCY_WINDOW_MS),
    abiVersion: mod._sq_abi_version(),
  };
}

function load(runId: number, spec: ScenarioSpec) {
  currentRunId = runId;
  if (run) { mod._sq_run_destroy(run); run = 0; }
  if (scenario) mod._sq_scenario_destroy(scenario);
  scenario = mod._sq_scenario_new(spec.preset);
  for (const o of spec.overrides) {
    if (o.field === Field.SEED) setU64(o.field, o.index, o.value);
    else if (o.field === Field.PHASE_START_MS || o.field === Field.PHASE_END_MS || o.field === Field.EVENT_AT_MS || o.field === Field.HORIZON_MS) setU64(o.field, o.index, o.value);
    else mod._sq_scenario_set(scenario, o.field, o.index, Math.max(0, Math.floor(o.value)) >>> 0, 0);
  }
  if (spec.loadPermille !== 1000) {
    for (let c = 0; c < get(Field.CLASS_COUNT); c++) {
      const r = Math.round((get(Field.CLASS_RATE_MILLI, c) * spec.loadPermille) / 1000);
      mod._sq_scenario_set(scenario, Field.CLASS_RATE_MILLI, c, r >>> 0, 0);
    }
  }
  if (spec.extraPhases.length > 0) {
    const phases: { startMs: number; endMs: number; multiplierPermille: number }[] = [];
    for (let p = 0; p < get(Field.PHASE_COUNT); p++) {
      phases.push({ startMs: get(Field.PHASE_START_MS, p), endMs: get(Field.PHASE_END_MS, p), multiplierPermille: get(Field.PHASE_MULTIPLIER_PERMILLE, p) });
    }
    phases.push(...spec.extraPhases);
    phases.sort((a, b) => a.startMs - b.startMs);
    mod._sq_scenario_set(scenario, Field.PHASE_COUNT, 0, Math.min(phases.length, 8), 0);
    phases.slice(0, 8).forEach((p, i) => {
      setU64(Field.PHASE_START_MS, i, p.startMs);
      setU64(Field.PHASE_END_MS, i, p.endMs);
      mod._sq_scenario_set(scenario, Field.PHASE_MULTIPLIER_PERMILLE, i, p.multiplierPermille, 0);
    });
  }
  if (mod._sq_scenario_validate(scenario) !== 0) {
    post({
      type: 'invalid', runId,
      field: mod.UTF8ToString(mod._sq_last_error_field()),
      index: mod._sq_last_error_index(),
      message: mod.UTF8ToString(mod._sq_last_error_message()),
    });
    return;
  }
  policies = spec.policies.slice();
  if (buildRun() <= 0) {
    post({ type: 'invalid', runId, field: mod.UTF8ToString(mod._sq_last_error_field()) || 'run', index: -1, message: mod.UTF8ToString(mod._sq_last_error_message()) || 'could not create run' });
    run = 0;
    return;
  }
  post({ type: 'loaded', runId, info: describe() });
  sendFrames(runId, 0, false);
}

function sendFrames(runId: number, seq: number, rerun: boolean) {
  const frames = [];
  const series: SeriesPoint[][] = [];
  const resultHashes: string[] = [];
  for (let lane = 0; lane < policies.length; lane++) {
    const n = mod._sq_run_frame(run, lane, scratch, scratchWords);
    if (n < 0) throw new Error(`sq_run_frame failed (${n})`);
    frames.push(parseFrame(words(scratch, n)));
    const from = seriesSent[lane];
    const got = mod._sq_run_series(run, lane, from, scratch, Math.min(SERIES_MAX, Math.floor(scratchWords / 8)));
    series.push(got > 0 ? parseSeries(words(scratch, got * 8), got) : []);
    seriesSent[lane] = from + Math.max(0, got);
    mod._sq_run_result_hash(run, lane, scratch, scratch + 4);
    const [lo, hi] = words(scratch, 2);
    resultHashes.push(hex64(lo, hi));
  }
  post({ type: 'frames', runId, seq, t: Math.max(0, mod._sq_run_now(run) | 0), frames, series, rerun, resultHashes });
}

function seek(runId: number, seq: number, t: number) {
  if (runId !== currentRunId || !run) return;
  let rerun = false;
  if (t < mod._sq_run_now(run)) {
    buildRun(); // deterministic re-run from t = 0
    rerun = true;
  }
  mod._sq_run_step_to(run, Math.max(0, Math.floor(t)));
  sendFrames(runId, seq, rerun);
}

self.onmessage = (ev: MessageEvent<ToWorker>) => {
  const m = ev.data;
  try {
    if (m.type === 'init') { void start(m.wasmUrl); return; }
    if (!mod) return;
    if (m.type === 'load') load(m.runId, m.spec);
    else if (m.type === 'seek') seek(m.runId, m.seq, m.t);
    else if (m.type === 'runToEnd') seek(m.runId, m.seq, mod._sq_run_horizon(run));
    else if (m.type === 'job') {
      if (m.runId !== currentRunId || !run) return;
      const records = [];
      for (let lane = 0; lane < policies.length; lane++) {
        const n = mod._sq_run_job(run, lane, m.id, scratch, 16);
        if (n > 0) records.push(parseJob(m.id, words(scratch, n)));
      }
      post({ type: 'job', runId: m.runId, seq: m.seq, records });
    }
  } catch (e) {
    post({ type: 'fatal', message: e instanceof Error ? e.message : String(e) });
  }
};

// The UI sends 'init' with the absolute URL of surgeq.mjs (it knows the page
// base; the Worker's own URL is inside assets/), then waits for 'ready'.
async function start(wasmUrl: string) {
  try {
    const factory = (await import(/* @vite-ignore */ wasmUrl)).default as () => Promise<SurgeQModule>;
    mod = await factory();
    if (mod._sq_abi_version() !== ABI_VERSION) {
      post({ type: 'fatal', message: `engine ABI ${mod._sq_abi_version()} does not match UI ABI ${ABI_VERSION}. Rebuild the WASM target.` });
      return;
    }
    scratchWords = FRAME_WORDS * 2 + SERIES_MAX * 8;
    scratch = mod._sq_alloc(scratchWords * 4);
    post({ type: 'ready', abiVersion: ABI_VERSION });
  } catch (e) {
    post({ type: 'fatal', message: `Could not load the WebAssembly engine: ${e instanceof Error ? e.message : String(e)}` });
  }
}
