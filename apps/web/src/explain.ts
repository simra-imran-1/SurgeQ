// Plain-language captions for the engine's event log, used by the guided demo
// mode. The engine makes every decision; this only words what it reported.
import type { ClassInfo, Frame, LogItem, PolicyId } from './engine/abi';
import { ClassFlag, LogKind, Outcome } from './engine/abi';

export type Tone = 'good' | 'bad' | 'info';
export interface Caption { key: string; time: number; id: number; tone: Tone; text: string }

function servedWhy(policy: PolicyId, item: LogItem, frame: Frame, classes: ClassInfo[]): string {
  if (item.attempt > 0) return `retry ${item.attempt} after a failure`;
  switch (policy) {
    case 0: return 'oldest job in the queue';
    case 1: return 'highest class priority';
    case 2: return 'earliest deadline';
    case 3: return 'best value per ms of work';
    default: {
      const promoted = frame.log.some((e) => e.kind === LogKind.Promote && e.id === item.id && e.time <= item.time);
      const critical = ((classes[item.cls]?.flags ?? 0) & ClassFlag.CRITICAL) !== 0;
      if (promoted) return 'urgent lane: its deadline is close';
      return critical ? 'critical job with the best value per ms' : 'best value per ms of work';
    }
  }
}

const OUTCOME_TEXT: Record<number, [Tone, string]> = {
  [Outcome.OnTime]: ['good', 'finished on time'],
  [Outcome.Late]: ['bad', 'finished late and earned nothing'],
  [Outcome.ShedIncoming]: ['bad', 'turned away: the queue was full'],
  [Outcome.ShedResident]: ['bad', 'evicted to make room for a more valuable job'],
  [Outcome.ExpiredActual]: ['bad', 'missed its deadline while waiting'],
  [Outcome.ExpiredPredicted]: ['bad', 'dropped early: it could no longer make its deadline'],
  [Outcome.RejectedAdmission]: ['bad', 'rejected at the door'],
  [Outcome.RejectedProducer]: ['bad', 'rejected: the pending buffer was full'],
  [Outcome.DeadLetter]: ['bad', 'failed too many times'],
  [Outcome.ProducerTimeout]: ['bad', 'gave up waiting for space'],
};

/** The newest interesting events in a lane, newest first. Merges of duplicate updates are skipped. */
export function captions(frame: Frame | undefined, classes: ClassInfo[], max = 3): Caption[] {
  if (!frame) return [];
  const out: Caption[] = [];
  for (let i = frame.log.length - 1; i >= 0 && out.length < max; i--) {
    const e = frame.log[i];
    const name = classes[e.cls]?.name ?? 'job';
    const key = `${e.time}-${e.id}-${e.kind}-${e.outcome}`;
    switch (e.kind) {
      case LogKind.Dispatch:
        out.push({ key, time: e.time, id: e.id, tone: 'info', text: `Served #${e.id} ${name} on worker ${e.worker + 1}: ${servedWhy(frame.policy, e, frame, classes)}` });
        break;
      case LogKind.Terminal: {
        const t = OUTCOME_TEXT[e.outcome];
        if (t) out.push({ key, time: e.time, id: e.id, tone: t[0], text: `#${e.id} ${name} ${t[1]}` });
        break;
      }
      case LogKind.Promote:
        out.push({ key, time: e.time, id: e.id, tone: 'info', text: `#${e.id} ${name} moved to the urgent lane: deadline is close` });
        break;
      case LogKind.Retry:
        out.push({ key, time: e.time, id: e.id, tone: 'bad', text: `#${e.id} ${name} failed and will retry` });
        break;
      case LogKind.Pending:
        out.push({ key, time: e.time, id: e.id, tone: 'info', text: `#${e.id} ${name} is protected: waiting for space instead of being dropped` });
        break;
      case LogKind.Capacity:
        out.push({ key, time: e.time, id: e.id, tone: 'info', text: `Capacity changed to ${e.id} workers` });
        break;
    }
  }
  return out;
}
