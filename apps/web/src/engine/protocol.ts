// Messages between the UI thread and the engine Worker.
import type { ClassInfo, Frame, JobRecord, Override, PolicyId, SeriesPoint } from './abi';

export interface ScenarioSpec {
  preset: number;
  overrides: Override[];
  policies: PolicyId[];
  /** Scales every class's arrival rate (1000 = as in the preset). */
  loadPermille: number;
  /** Extra traffic surges added on top of the preset's own phases. */
  extraPhases: { startMs: number; endMs: number; multiplierPermille: number }[];
}

export type ToWorker =
  | { type: 'init'; wasmUrl: string }
  | { type: 'load'; runId: number; spec: ScenarioSpec }
  | { type: 'seek'; runId: number; seq: number; t: number }
  | { type: 'job'; runId: number; seq: number; id: number }
  | { type: 'runToEnd'; runId: number; seq: number };

export interface ScenarioInfo {
  horizonMs: number;
  traceSize: number;
  traceHash: string;
  workers: number;
  queueCapacity: number;
  seed: string;
  expectedArrivals: number;
  classes: ClassInfo[];
  phases: { startMs: number; endMs: number; multiplier: number }[];
  capacityEvents: { atMs: number; workers: number }[];
  fullMode: boolean;
  alpha: number;
  urgencyWindowMs: number;
  abiVersion: number;
}

export type FromWorker =
  | { type: 'ready'; abiVersion: number }
  | { type: 'loaded'; runId: number; info: ScenarioInfo }
  | { type: 'invalid'; runId: number; field: string; index: number; message: string }
  | { type: 'frames'; runId: number; seq: number; t: number; frames: Frame[]; series: SeriesPoint[][]; rerun: boolean; resultHashes: string[] }
  | { type: 'job'; runId: number; seq: number; records: JobRecord[] }
  | { type: 'fatal'; message: string };
