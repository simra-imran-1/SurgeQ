// The home page's live preview: a recording of the real engine (dispatch
// scenario, seed 42, FIFO vs SurgeQ) replayed at 4x. Regenerate it with
// `npm run hero-trace` after changing the engine.
import { useEffect, useState } from 'react';
import type { ClassInfo } from '../engine/abi';
import { Glyph } from '../components/Glyph';
import { reducedMotion } from '../motion';
import trace from './heroTrace.json';

interface Sample { v: number; d: number; w: number[]; q: number[][] }
const classes = trace.classes as unknown as ClassInfo[];
const lanes = trace.lanes as Sample[][];
const N = lanes[0].length;
const SPEED = 4;
const HOLD_MS = 2500;

export function Hero() {
  const [i, setI] = useState(() => (reducedMotion() ? N - 1 : 0));
  useEffect(() => {
    if (reducedMotion()) return;
    let raf = 0;
    let start = performance.now();
    const loop = (now: number) => {
      const ms = Math.max(0, now - start) * SPEED;
      const k = Math.floor(ms / trace.stepMs);
      if (k >= N) {
        setI(N - 1);
        if (ms / SPEED > (N * trace.stepMs) / SPEED + HOLD_MS) start = now;
      } else setI(k);
      raf = requestAnimationFrame(loop);
    };
    raf = requestAnimationFrame(loop);
    return () => cancelAnimationFrame(raf);
  }, []);
  const t = i * trace.stepMs;
  const surge = t >= 15000 && t < 30000;
  return (
    <div className={`hero-card${surge ? ' surging' : ''}`} aria-label="Live preview: FIFO and SurgeQ on the same 60 s of emergency dispatch traffic">
      <div className="hero-card-top">
        <span className="cap">Emergency dispatch · same traffic, 4 workers</span>
        <span className="num cap">{(t / 1000).toFixed(0).padStart(2, '0')} s {surge && <b className="surge-tag">surge</b>}</span>
      </div>
      {lanes.map((lane, li) => {
        const s = lane[i];
        return (
          <div key={li} className="mini">
            <div className="mini-head">
              <span className="who">{trace.policies[li]}</span>
              <span className={`metric${li === 1 ? ' hotc' : ' dim'}`}>{s.v < 0 ? '–' : `${(s.v / 10).toFixed(0)}%`}</span>
            </div>
            <div className="mini-flow">
              <div className="mini-queue">
                <div className="depthbar"><div style={{ width: `${Math.min(1, s.d / trace.queueCapacity) * 100}%` }} /></div>
                <div className="tokens">{s.q.map(([id, c]) => <span key={id} className="token"><Glyph classes={classes} cls={c} size={9} /></span>)}</div>
              </div>
              <div className="mini-workers">
                {s.w.map((c, k) => <span key={k} className={`mw${c >= 0 ? ' busy' : c === -2 ? ' off' : ''}`}>{c >= 0 && <Glyph classes={classes} cls={c} size={10} />}</span>)}
              </div>
            </div>
          </div>
        );
      })}
      <div className="hero-progress"><div style={{ width: `${(i / (N - 1)) * 100}%` }} /></div>
      <p className="cap">Value delivered on time. Recorded from the real engine, replayed at 4x.</p>
    </div>
  );
}
