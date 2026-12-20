import type { ClassInfo, Frame, PolicyId, SeriesPoint } from '../engine/abi';
import { Outcome, POLICIES, WEB_POLICIES } from '../engine/abi';
import type { Caption } from '../explain';
import { int, pct } from '../format';
import { useFlip, useTween } from '../motion';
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
  captions: Caption[] | null;
  surging: boolean;
  onPolicy: (p: PolicyId) => void;
  onInspect: (id: number) => void;
  selected: number | null;
}

function Score({ ppm }: { ppm: number | null }) {
  const v = useTween(ppm ?? 0);
  // data-value holds the exact engine number (the smoke test reads it); the text eases towards it.
  return <div className="big" data-value={ppm === null ? '' : pct(ppm)}>{ppm === null ? '–' : pct(Math.round(v))}</div>;
}

export function Lane({ lane, frame, series, classes, horizonMs, queueCapacity, policy, captions, surging, onPolicy, onInspect, selected }: Props) {
  const f = frame;
  const depth = f ? f.ready + f.retryWait : 0;
  const heat = Math.min(1, depth / Math.max(1, queueCapacity));
  const o = (k: number) => (f ? f.outcomes[k] : 0);
  const started = !!f && f.offered > 0;
  const latest = captions?.[0]?.id ?? -1;
  const tokens = useFlip<HTMLDivElement>(f);
  const counts: [string, number, boolean][] = [
    ['on time', o(Outcome.OnTime), false],
    ['late', o(Outcome.Late), true],
    ['shed', o(Outcome.ShedIncoming) + o(Outcome.ShedResident), true],
    ['expired', o(Outcome.ExpiredActual) + o(Outcome.ExpiredPredicted), true],
    ['dead letter', o(Outcome.DeadLetter), true],
    ['rejected', o(Outcome.RejectedProducer) + o(Outcome.ProducerTimeout), true],
    ['merged', o(Outcome.Coalesced) + o(Outcome.Duplicate), false],
    ['promoted', f?.promotions ?? 0, false],
  ];
  return (
    <section className={`panel lane${surging ? ' surging' : ''}`} aria-label={`Lane ${lane + 1}: ${POLICIES[policy]}`}>
      <div className="heat" style={{ opacity: heat }} />
      <div className="lane-top">
        <label>
          <span className="sr-only">Policy for lane {lane + 1}</span>
          <select className="policy" value={policy} onChange={(e) => onPolicy(Number(e.target.value) as PolicyId)}>
            {WEB_POLICIES.map((i) => <option key={i} value={i}>{POLICIES[i]}</option>)}
          </select>
        </label>
        <div className="score">
          <Score ppm={f && f.eligibleValue > 0 ? f.valuePpm : null} />
          <div className="lbl">value delivered</div>
        </div>
      </div>

      <div className="flow">
        <div className="queuebox">
          <div className="meta">
            <span>Queue <span className="num">{depth}</span><span className="faint">/{queueCapacity}</span>
              {f && f.pending > 0 && <> · waiting <span className="num">{f.pending}</span></>}
              {f && f.retryWait > 0 && <> · retrying <span className="num">{f.retryWait}</span></>}</span>
            <span className="faint">next served first →</span>
          </div>
          <div className="depthbar"><div style={{ width: `${heat * 100}%` }} /></div>
          <div className="tokens" role="list" aria-label="Queued jobs, next to be served first" ref={tokens}>
            {f?.queue.map((q) => (
              <button key={q.id} data-key={q.id} role="listitem" className={`token${selected === q.id ? ' sel' : ''}${latest === q.id ? ' just' : ''}`}
                title={`#${q.id} ${classes[q.cls]?.name ?? ''}`} aria-label={`Job ${q.id}, ${classes[q.cls]?.name ?? ''}`} onClick={() => onInspect(q.id)}>
                <Glyph classes={classes} cls={q.cls} size={11} />
              </button>
            ))}
            {f && f.ready > f.queue.length && <span className="faint more">+{f.ready - f.queue.length}</span>}
            {!started && <span className="empty">Press Play to send traffic</span>}
          </div>
        </div>
        <div className={`workers${(f?.workers ?? 0) > 4 ? ' many' : ''}`} aria-label="Workers">
          {f?.workerStates.map((w, i) => {
            const prog = w.busy && w.finishMs > w.startMs ? Math.min(1, (f.now - w.startMs) / (w.finishMs - w.startMs)) : 0;
            const cls = `worker${w.busy ? ' busy' : ''}${!w.enabled && !w.busy ? ' off' : ''}${w.draining ? ' draining' : ''}${w.busy && w.jobId === latest ? ' just' : ''}`;
            return (
              <button key={i} className={cls} disabled={!w.busy} onClick={() => w.busy && onInspect(w.jobId)}
                title={w.busy ? `Worker ${i + 1}: job #${w.jobId}` : w.enabled ? `Worker ${i + 1}: idle` : `Worker ${i + 1}: offline`}
                aria-label={w.busy ? `Worker ${i + 1} running job ${w.jobId}` : `Worker ${i + 1} ${w.enabled ? 'idle' : 'offline'}`}>
                {w.busy ? <Glyph classes={classes} cls={w.cls} size={14} /> : <span className="faint idle">{w.enabled ? 'idle' : 'off'}</span>}
                <div className="prog" style={{ width: `${prog * 100}%` }} />
              </button>
            );
          })}
        </div>
      </div>

      {captions && (
        <ol className="captions" aria-live="polite" aria-label="Latest decisions">
          {captions.length === 0 && <li className="faint">Decisions will be explained here as they happen.</li>}
          {captions.map((c, i) => (
            <li key={c.key} className={`cap-${c.tone}${i ? ' old' : ''}`}>
              <span className="t num">{(c.time / 1000).toFixed(2)}s</span>
              <button className="link" onClick={() => onInspect(c.id)}>{c.text}</button>
            </li>
          ))}
        </ol>
      )}

      <div className="stats">
        <span><b className="num">{f && f.offered ? pct(f.hitPpm) : '–'}</b> deadlines hit</span>
        <span><b className="num">{f ? pct(f.utilPpm, 0) : '–'}</b> utilization</span>
        <span><b className="num">{f && f.hasLatency ? `${int(f.p95)} ms` : '–'}</b> p95 latency</span>
      </div>
      <div className="counts">
        {counts.filter(([, n], i) => i < 4 || n > 0).map(([k, n, bad]) => (
          <span key={k} className={bad && n > 0 ? 'bad' : undefined}>{k} <b className="num">{int(n)}</b></span>
        ))}
      </div>

      <details className="breakdown">
        <summary>Details</summary>
        <Sparkline points={series} horizonMs={horizonMs} queueCapacity={queueCapacity} now={f?.now ?? 0} />
        <div className="legend-inline"><span><i className="sw-depth" /> queue depth</span><span><i className="sw-value" /> value delivered so far</span></div>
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
