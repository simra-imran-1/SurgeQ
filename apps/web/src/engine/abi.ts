// Mirror of engine/include/surgeq/c_api.h and the frame layout in docs/ABI.md.
// Keep in step with SQ_ABI_VERSION.

export const ABI_VERSION = 3;

export const Field = {
  SEED: 0, HORIZON_MS: 1, WORKERS: 2, QUEUE_CAPACITY: 3, PENDING_CAPACITY: 4,
  PENDING_MAX_WAIT_MS: 5, DEDUPE_CAPACITY: 6, CLASS_COUNT: 7, PHASE_COUNT: 8,
  CAPACITY_EVENT_COUNT: 9, ALPHA: 10, URGENCY_WINDOW_MS: 11, FULL_MODE: 12,
  PREDICTED_EXPIRY: 13, SHEDDING: 14, ADMISSION: 15, INTERACTIVE: 16, EXPIRE_PROTECTED: 17,
  CLASS_FLAGS: 32, CLASS_VALUE: 33, CLASS_DEADLINE_MS: 34, CLASS_SERVICE_MIN_MS: 35,
  CLASS_SERVICE_MAX_MS: 36, CLASS_EST_ERROR_PCT: 37, CLASS_RATE_MILLI: 38, CLASS_PRIORITY: 39,
  CLASS_FAILURE_PPM: 40, CLASS_MAX_RETRIES: 41, CLASS_COALESCE_KEYS: 42, CLASS_DUPLICATE_PPM: 43,
  CLASS_WAIT_TARGET_MS: 44,
  PHASE_START_MS: 64, PHASE_END_MS: 65, PHASE_MULTIPLIER_PERMILLE: 66,
  EVENT_AT_MS: 80, EVENT_WORKERS: 81,
} as const;

export const ClassFlag = { CRITICAL: 1, PROTECTED: 2, COALESCIBLE: 4 } as const;

export const POLICIES = ['FIFO', 'Priority', 'EDF', 'Density', 'SurgeQ'] as const;
/** Policies offered in the web simulator (EDF and Density stay in the engine and CLI). */
export const WEB_POLICIES = [0, 1, 4] as const;
export type PolicyId = 0 | 1 | 2 | 3 | 4;

export const PRESETS = [
  { id: 0, name: 'Emergency dispatch', blurb: 'Urgent requests, location pings, paperwork. Surge x4 at 15-30 s, two units offline at 40-45 s.' },
  { id: 1, name: 'Checkout flash sale', blurb: 'Protected payments with retries, inventory holds, emails, analytics. Flash sale x3 at 20-40 s.' },
  { id: 2, name: 'Alert storm', blurb: 'Rare on-call pages buried under duplicate alerts and metric batches. Storm x3 at 10-30 s.' },
] as const;

export const OUTCOMES = [
  'in flight', 'on time', 'late', 'shed (incoming)', 'shed (evicted)', 'expired',
  'expired (predicted)', 'rejected (admission)', 'rejected (buffer full)', 'coalesced',
  'duplicate', 'dead letter', 'producer timeout',
] as const;
export const Outcome = {
  None: 0, OnTime: 1, Late: 2, ShedIncoming: 3, ShedResident: 4, ExpiredActual: 5,
  ExpiredPredicted: 6, RejectedAdmission: 7, RejectedProducer: 8, Coalesced: 9,
  Duplicate: 10, DeadLetter: 11, ProducerTimeout: 12,
} as const;

export const LogKind = { Dispatch: 1, Retry: 2, Terminal: 3, Promote: 4, Pending: 5, Capacity: 6 } as const;

export interface ClassInfo {
  name: string;
  flags: number;
  value: number;
  deadlineMs: number;
  serviceMinMs: number;
  serviceMaxMs: number;
  ratePerSec: number;
  priority: number;
}

export interface WorkerState {
  busy: boolean; enabled: boolean; draining: boolean;
  jobId: number; cls: number; startMs: number; finishMs: number;
}
export interface ClassCounts {
  offered: number; onTime: number; late: number; shed: number; expired: number;
  merged: number; other: number; inFlight: number;
}
export interface QueueItem { id: number; cls: number; urgent: boolean }
export interface LogItem { time: number; id: number; kind: number; outcome: number; attempt: number; worker: number; cls: number }

export interface Frame {
  now: number;
  policy: PolicyId;
  ready: number; pending: number; running: number; retryWait: number;
  workers: number; classCount: number; queueCapacity: number;
  valuePpm: number; hitPpm: number; utilPpm: number;
  p50: number; p95: number; p99: number; hasLatency: boolean;
  onTimeValue: number; eligibleValue: number;
  offered: number; maxQueueDepth: number; evictions: number; promotions: number; attempts: number;
  outcomes: number[];
  logTotal: number; seriesSize: number; finished: boolean;
  workerStates: WorkerState[];
  classes: ClassCounts[];
  queue: QueueItem[];
  heap: QueueItem[];
  log: LogItem[];
}

const MAGIC = 0x53514652;

/** Decodes the uint32 frame words written by sq_run_frame. */
export function parseFrame(w: Uint32Array): Frame {
  if (w[0] !== MAGIC || w[1] !== 1) throw new Error('frame: bad magic or version');
  const u64 = (i: number) => w[i] + w[i + 1] * 2 ** 32;
  const f: Frame = {
    now: u64(2), policy: w[4] as PolicyId,
    ready: w[5], pending: w[6], running: w[7], retryWait: w[8],
    workers: w[9], classCount: w[10], queueCapacity: w[11],
    valuePpm: w[12], hitPpm: w[13], utilPpm: w[14],
    p50: w[15], p95: w[16], p99: w[17], hasLatency: w[18] === 1,
    onTimeValue: u64(19), eligibleValue: u64(21),
    offered: w[23], maxQueueDepth: w[24], evictions: w[25], promotions: w[26], attempts: w[27],
    outcomes: Array.from(w.subarray(28, 41)),
    logTotal: u64(41), seriesSize: w[43], finished: w[44] === 1,
    workerStates: [], classes: [], queue: [], heap: [], log: [],
  };
  let i = 48;
  for (let k = 0; k < f.workers; k++, i += 6) {
    const bits = w[i];
    f.workerStates.push({
      busy: (bits & 1) !== 0, enabled: (bits & 2) !== 0, draining: (bits & 4) !== 0,
      jobId: w[i + 1], cls: w[i + 2], startMs: w[i + 3], finishMs: w[i + 4],
    });
  }
  for (let k = 0; k < f.classCount; k++, i += 8) {
    f.classes.push({
      offered: w[i], onTime: w[i + 1], late: w[i + 2], shed: w[i + 3], expired: w[i + 4],
      merged: w[i + 5], other: w[i + 6], inFlight: w[i + 7],
    });
  }
  const q = w[i++];
  for (let k = 0; k < q; k++, i += 2) f.queue.push({ id: w[i], cls: w[i + 1] & 0xff, urgent: false });
  const h = w[i++];
  for (let k = 0; k < h; k++, i += 2) f.heap.push({ id: w[i], cls: w[i + 1] & 0xff, urgent: ((w[i + 1] >> 8) & 1) === 1 });
  const l = w[i++];
  for (let k = 0; k < l; k++, i += 4) {
    const b = w[i + 2];
    f.log.push({ time: w[i], id: w[i + 1], kind: b & 0xff, outcome: (b >> 8) & 0xff, attempt: (b >> 16) & 0xff, worker: b >>> 24, cls: w[i + 3] });
  }
  return f;
}

export interface SeriesPoint { time: number; depth: number; pending: number; busy: number; enabled: number; onTimeValue: number; eligibleValue: number }

export function parseSeries(w: Uint32Array, count: number): SeriesPoint[] {
  const out: SeriesPoint[] = [];
  for (let k = 0; k < count; k++) {
    const i = k * 8;
    out.push({
      time: w[i], depth: w[i + 1], pending: w[i + 2], busy: w[i + 3] & 0xffff, enabled: w[i + 3] >>> 16,
      onTimeValue: w[i + 4] + w[i + 5] * 2 ** 32, eligibleValue: w[i + 6] + w[i + 7] * 2 ** 32,
    });
  }
  return out;
}

export interface JobRecord {
  id: number; time: number; deadline: number; value: number; estMs: number; cls: number;
  dedupeId: number; coalesceKey: number; outcome: number; endTime: number | null; attempts: number;
  firstService: number | null; firstAttemptFailed: boolean;
}

export function parseJob(id: number, w: Uint32Array): JobRecord {
  return {
    id, time: w[0], deadline: w[1], value: w[2], estMs: w[3], cls: w[4], dedupeId: w[5], coalesceKey: w[6],
    outcome: w[7], endTime: w[8] === 0xffffffff ? null : w[8], attempts: w[9],
    firstService: w[9] > 0 ? w[10] : null, firstAttemptFailed: w[11] === 1,
  };
}

/** A scenario edit applied on top of a preset: (field, index, value). */
export interface Override { field: number; index: number; value: number }
