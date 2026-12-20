import type { ClassInfo, Frame, PolicyId, SeriesPoint } from '../engine/abi';
import { Outcome, POLICIES, WEB_POLICIES } from '../engine/abi';
import { int, pct } from '../format';
import { Glyph } from './Glyph';
import { Sparkline } from './Sparkline';

interface Props {
  lane: number;
  frame: Frame | undefined;
  series: SeriesPoint[];
  classes: ClassInfo[];
  horizonMs: number;
  queueCapacity: number;
  policy: PolicyId;
  onPolicy: (p: PolicyId) => void;
  onInspect: (id: number) => void;
  selected: number | null;
}

export function Lane({ lane, frame, series, classes, horizonMs, queueCapacity, policy, onPolicy, onInspect, selected }: Props) {
  const f = frame;
  const depth = f ? f.ready + f.retryWait : 0;
  const heat = Math.min(1, depth / Math.max(1, queueCapacity));
  const o = (k: number) => (f ? f.outcomes[k] : 0);
  return (
    <section className="panel lane" aria-label={`Lane ${lane + 1}: ${POLICIES[policy]}`}>
      <div className="heat" style={{ opacity: heat }} />
      <div className="lane-top">
        <label>
          <span className="sr-only">Policy for lane {lane + 1}</span>
          <select value={policy} onChange={(e) => onPolicy(Number(e.target.value) as PolicyId)}>
            {WEB_POLICIES.map((i) => <option key={i} value={i}>{POLICIES[i]}</option>)}
          </select>
        </label>
        <div className="score">
          <div className="big">{f && f.eligibleValue > 0 ? pct(f.valuePpm) : '—'}</div>
          <div className="lbl">value delivered</div>
        </div>
      </div>
      <div className="kpis">
        <div className="kpi"><div className="v">{f && f.offered ? pct(f.hitPpm) : '—'}</div><div className="k">deadline hits</div></div>
        <div className="kpi"><div className="v">{f ? pct(f.utilPpm, 0) : '—'}</div><div className="k">utilization</div></div>
        <div className="kpi"><div className="v">{f && f.hasLatency ? `${f.p95} ms` : '—'}</div><div className="k">p95 latency</div></div>
      </div>
      <div className="flow">
        <div className="queuebox">
          <div className="meta">
            <span>queue <span className="num">{depth}</span>/<span className="num">{queueCapacity}</span>
              {f && f.pending > 0 && <> · pending <span className="num">{f.pending}</span></>}
              {f && f.retryWait > 0 && <> · retrying <span className="num">{f.retryWait}</span></>}</span>
            <span>max <span className="num">{f?.maxQueueDepth ?? 0}</span></span>
          </div>
          <div className="depthbar"><div style={{ width: `${heat * 100}%` }} /></div>
          <div className="tokens" role="list" aria-label="Queued jobs, next to be served first">
            {f?.queue.map((q, i) => (
              <button key={`${i}-${q.id}`} role="listitem" className="token" title={`#${q.id} ${classes[q.cls]?.name ?? ''}`}
                aria-label={`Job ${q.id}, ${classes[q.cls]?.name ?? ''}`} onClick={() => onInspect(q.id)}
                style={selected === q.id ? { outline: '2px solid var(--accent)', borderRadius: 3 } : undefined}>
                <Glyph classes={classes} cls={q.cls} size={11} />
              </button>
            ))}
            {f && f.ready > f.queue.length && <span className="faint" style={{ fontSize: 11 }}>+{f.ready - f.queue.length}</span>}
          </div>
        </div>
        <div className={`workers${(f?.workers ?? 0) > 4 ? ' many' : ''}`} aria-label="Workers">
          {f?.workerStates.map((w, i) => {
            const prog = w.busy && w.finishMs > w.startMs ? Math.min(1, (f.now - w.startMs) / (w.finishMs - w.startMs)) : 0;
            const cls = `worker${w.busy ? ' busy' : ''}${!w.enabled && !w.busy ? ' off' : ''}${w.draining ? ' draining' : ''}`;
            return (
              <button key={i} className={cls} disabled={!w.busy} onClick={() => w.busy && onInspect(w.jobId)}
                title={w.busy ? `Worker ${i + 1}: job #${w.jobId}` : w.enabled ? `Worker ${i + 1}: idle` : `Worker ${i + 1}: offline`}
                aria-label={w.busy ? `Worker ${i + 1} running job ${w.jobId}` : `Worker ${i + 1} ${w.enabled ? 'idle' : 'offline'}`}>
                {w.busy ? <Glyph classes={classes} cls={w.cls} size={14} /> : <span className="faint" style={{ fontSize: 11 }}>{w.enabled ? 'idle' : 'off'}</span>}
                <div className="prog" style={{ width: `${prog * 100}%` }} />
              </button>
            );
          })}
        </div>
      </div>
      <div className="counts">
        <span>on time <b>{int(o(Outcome.OnTime))}</b></span>
        <span className="bad">late <b>{int(o(Outcome.Late))}</b></span>
        <span className="bad">shed <b>{int(o(Outcome.ShedIncoming) + o(Outcome.ShedResident))}</b></span>
        <span className="bad">expired <b>{int(o(Outcome.ExpiredActual) + o(Outcome.ExpiredPredicted))}</b></span>
        {o(Outcome.DeadLetter) > 0 && <span className="bad">dead letter <b>{int(o(Outcome.DeadLetter))}</b></span>}
        {o(Outcome.RejectedProducer) + o(Outcome.ProducerTimeout) > 0 && (
          <span className="bad">producer rejected <b>{int(o(Outcome.RejectedProducer) + o(Outcome.ProducerTimeout))}</b></span>
        )}
        {o(Outcome.Coalesced) + o(Outcome.Duplicate) > 0 && <span>merged <b>{int(o(Outcome.Coalesced) + o(Outcome.Duplicate))}</b></span>}
        {f && f.promotions > 0 && <span>promoted <b>{int(f.promotions)}</b></span>}
      </div>
      <Sparkline points={series} horizonMs={horizonMs} queueCapacity={queueCapacity} now={f?.now ?? 0} />
      <details className="breakdown">
        <summary>Per-class breakdown</summary>
      <table className="classes">
        <thead>
          <tr><th>class</th><th>offered</th><th>on time</th><th>late</th><th>shed</th><th>expired</th><th>other</th><th>in flight</th></tr>
        </thead>
        <tbody>
          {f?.classes.map((c, i) => (
            <tr key={i}>
              <td><Glyph classes={classes} cls={i} size={9} /> {classes[i]?.name}</td>
              <td>{int(c.offered)}</td><td>{int(c.onTime)}</td><td>{int(c.late)}</td><td>{int(c.shed)}</td>
              <td>{int(c.expired)}</td><td>{int(c.merged + c.other)}</td><td>{int(c.inFlight)}</td>
            </tr>
          ))}
        </tbody>
      </table>
      </details>
    </section>
  );
}
