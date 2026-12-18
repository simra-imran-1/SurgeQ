import type { ClassInfo, JobRecord, PolicyId } from '../engine/abi';
import { ClassFlag, OUTCOMES, POLICIES } from '../engine/abi';
import { Glyph } from './Glyph';

interface Props { records: JobRecord[] | null; classes: ClassInfo[]; policies: PolicyId[]; onClose: () => void }

const flagText = (f: number) =>
  [f & ClassFlag.CRITICAL && 'critical', f & ClassFlag.PROTECTED && 'protected', f & ClassFlag.COALESCIBLE && 'coalescible']
    .filter(Boolean).join(', ') || 'none';

export function Inspector({ records, classes, policies, onClose }: Props) {
  if (!records || records.length === 0) {
    return (
      <section className="panel" aria-label="Job inspector">
        <h2>Job inspector</h2>
        <p className="muted">Click a queued job, a worker, a heap node or an event to see what happened to that job under each policy.</p>
      </section>
    );
  }
  const j = records[0];
  const c = classes[j.cls];
  return (
    <section className="panel" aria-label="Job inspector">
      <div className="row" style={{ justifyContent: 'space-between' }}>
        <h2 style={{ margin: 0 }}>Job #{j.id}</h2>
        <button className="btn small" onClick={onClose}>Close</button>
      </div>
      <dl className="kv" style={{ marginTop: 10 }}>
        <dt>class</dt><dd><Glyph classes={classes} cls={j.cls} size={10} /> {c?.name} <span className="faint">({flagText(c?.flags ?? 0)})</span></dd>
        <dt>arrived</dt><dd>{(j.time / 1000).toFixed(3)} s</dd>
        <dt>deadline</dt><dd>{(j.deadline / 1000).toFixed(3)} s <span className="faint">(+{j.deadline - j.time} ms)</span></dd>
        <dt>value</dt><dd>{j.value} pts</dd>
        <dt>estimate</dt><dd>{j.estMs} ms <span className="faint">(what schedulers see)</span></dd>
        {j.firstService !== null && <><dt>true service</dt><dd>{j.firstService} ms <span className="faint">(1st attempt{j.firstAttemptFailed ? ', failed' : ''})</span></dd></>}
        {j.dedupeId !== j.id && <><dt>re-send of</dt><dd>#{j.dedupeId}</dd></>}
        {(c?.flags ?? 0) & ClassFlag.COALESCIBLE ? <><dt>coalesce key</dt><dd>{j.coalesceKey}</dd></> : null}
      </dl>
      <table className="classes" style={{ marginTop: 12 }}>
        <thead><tr><th>policy</th><th>outcome</th><th>at</th><th>attempts</th></tr></thead>
        <tbody>
          {records.map((r, lane) => (
            <tr key={lane}>
              <td>{POLICIES[policies[lane]]}</td>
              <td style={{ color: r.outcome === 1 ? 'var(--good)' : r.outcome === 0 ? 'var(--muted)' : '#ff8a6b' }}>{OUTCOMES[r.outcome]}</td>
              <td>{r.endTime === null ? '—' : `${(r.endTime / 1000).toFixed(3)} s`}</td>
              <td>{r.attempts}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </section>
  );
}
