import type { ScenarioInfo } from '../engine/protocol';
import { clock } from '../format';

interface Props {
  info: ScenarioInfo;
  t: number;
  playing: boolean;
  speed: number;
  onPlay: () => void;
  onPause: () => void;
  onSeek: (t: number) => void;
  onStep: (dt: number) => void;
  onSpeed: (s: number) => void;
  onReset: () => void;
  onRunToEnd: () => void;
}

const SPEEDS = [0.25, 0.5, 1, 2, 4, 8];

export function Timeline({ info, t, playing, speed, onPlay, onPause, onSeek, onStep, onSpeed, onReset, onRunToEnd }: Props) {
  const H = info.horizonMs;
  return (
    <section className="timeline" aria-label="Timeline">
      <div className="row">
        {playing
          ? <button className="btn primary" onClick={onPause} aria-keyshortcuts="Space">Pause</button>
          : <button className="btn primary" onClick={onPlay} aria-keyshortcuts="Space">{t >= H ? 'Replay' : 'Play'}</button>}
        <button className="btn" onClick={() => onStep(-100)} aria-label="Back 100 ms">−100 ms</button>
        <button className="btn" onClick={() => onStep(100)} aria-label="Forward 100 ms">+100 ms</button>
        <button className="btn" onClick={onReset}>Reset</button>
        <button className="btn" onClick={onRunToEnd}>Jump to end</button>
        <label className="row" style={{ gap: 6 }}>
          <span className="muted">speed</span>
          <select value={speed} onChange={(e) => onSpeed(Number(e.target.value))}>
            {SPEEDS.map((s) => <option key={s} value={s}>{s}x</option>)}
          </select>
        </label>
        <span className="num" style={{ marginLeft: 'auto', fontSize: 18 }}>{clock(t)} <span className="faint">/ {clock(H)}</span></span>
      </div>
      <div className="track">
        {info.phases.map((p, i) => (
          <div key={i} className="band" title={`rate x${p.multiplier} from ${p.startMs / 1000}s to ${p.endMs / 1000}s`}
            style={{ left: `${(p.startMs / H) * 100}%`, width: `${((p.endMs - p.startMs) / H) * 100}%` }} />
        ))}
        {info.capacityEvents.map((e, i) => (
          <div key={i} className="ev" title={`${e.workers} workers from ${e.atMs / 1000}s`} style={{ left: `${(e.atMs / H) * 100}%` }} />
        ))}
        <input type="range" min={0} max={H} step={10} value={t} aria-label="Virtual time (ms)"
          onChange={(e) => onSeek(Number(e.target.value))}
          onKeyDown={(e) => {
            if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
              e.preventDefault();
              onStep((e.key === 'ArrowLeft' ? -1 : 1) * (e.shiftKey ? 1000 : 100));
            }
          }} />
      </div>
      <div className="legend">
        <span><span style={{ width: 16, height: 8, background: 'rgba(255,75,31,0.35)', borderRadius: 2, display: 'inline-block' }} /> traffic surge</span>
        <span><span style={{ width: 2, height: 12, background: 'var(--warn)', display: 'inline-block' }} /> capacity change</span>
        <span>Seeking back re-runs the simulation from 0 s: same seed, same result.</span>
      </div>
    </section>
  );
}
