// Terse, console-style lines for the engine's event log, shared by the lane
// captions (Explain mode) and the Events tab. The engine makes every
// decision; this only words what it reported.
import type { ClassInfo, Frame, LogItem, PolicyId } from './engine/abi';
import { ClassFlag, LogKind, Outcome } from './engine/abi';

export type Tone = 'good' | 'bad' | 'warn' | 'info';
export interface Line { key: string; time: number; id: number; tone: Tone; text: string }

/** First word of the class name: "Dispatch", "Location", "Paperwork", "Payment". */
const short = (classes: ClassInfo[], cls: number) => (classes[cls]?.name ?? 'job').split(' ')[0];

function servedWhy(policy: PolicyId, item: LogItem, frame: Frame, classes: ClassInfo[]): string {
  if (item.attempt > 0) return `retry ${item.attempt}`;
  switch (policy) {
    case 0: return 'oldest';
    case 1: return 'top priority';
    case 2: return 'earliest deadline';
    case 3: return 'highest value/ms';
    default: {
      const promoted = frame.log.some((e) => e.kind === LogKind.Promote && e.id === item.id && e.time <= item.time);
      if (promoted) return 'urgent lane';
      return ((classes[item.cls]?.flags ?? 0) & ClassFlag.CRITICAL) ? 'critical, highest value/ms' : 'highest value/ms';
    }
  }
}

const OUTCOME: Record<number, [Tone, string]> = {
  [Outcome.OnTime]: ['good', 'on time'],
  [Outcome.Late]: ['warn', 'late · 0 pts'],
  [Outcome.ShedIncoming]: ['bad', 'shed · queue full'],
  [Outcome.ShedResident]: ['bad', 'evicted · lower value'],
  [Outcome.ExpiredActual]: ['bad', 'expired · deadline missed'],
  [Outcome.ExpiredPredicted]: ['bad', "dropped · can't make deadline"],
  [Outcome.RejectedAdmission]: ['bad', 'rejected · admission'],
  [Outcome.RejectedProducer]: ['bad', 'rejected · buffer full'],
  [Outcome.Coalesced]: ['info', 'merged · newer update'],
  [Outcome.Duplicate]: ['info', 'duplicate · ignored'],
  [Outcome.DeadLetter]: ['bad', 'dead letter · out of retries'],
  [Outcome.ProducerTimeout]: ['bad', 'gave up · no space'],
};

/** One log entry as a line, or null for entries that carry no outcome. */
export function describe(e: LogItem, frame: Frame, classes: ClassInfo[]): Line | null {
  const key = `${e.time}-${e.id}-${e.kind}-${e.outcome}`;
  const job = `#${e.id} ${short(classes, e.cls)}`;
  const line = (tone: Tone, text: string): Line => ({ key, time: e.time, id: e.id, tone, text });
  switch (e.kind) {
    case LogKind.Dispatch: return line('info', `w${e.worker + 1} · ${job} → ${servedWhy(frame.policy, e, frame, classes)}`);
    case LogKind.Terminal: { const o = OUTCOME[e.outcome]; return o ? line(o[0], `${job} · ${o[1]}`) : null; }
    case LogKind.Promote: return line('info', `${job} → urgent lane`);
    case LogKind.Retry: return line('warn', `${job} · failed, retry ${e.attempt}`);
    case LogKind.Pending: return line('info', `${job} · protected, waiting`);
    case LogKind.Capacity: return line('warn', `capacity → ${e.id} workers`);
    default: return null;
  }
}

/** The newest decisions in a lane, newest first, skipping merges of duplicate updates. */
export function captions(frame: Frame | undefined, classes: ClassInfo[], max = 3): Line[] {
  if (!frame) return [];
  const out: Line[] = [];
  for (let i = frame.log.length - 1; i >= 0 && out.length < max; i--) {
    const e = frame.log[i];
    if (e.kind === LogKind.Terminal && (e.outcome === Outcome.Coalesced || e.outcome === Outcome.Duplicate)) continue;
    const l = describe(e, frame, classes);
    if (l) out.push(l);
  }
  return out;
}
