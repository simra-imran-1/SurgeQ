import type { ReactNode } from 'react';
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

const SPEEDS = [0.1, 0.25, 0.5, 1, 2, 4, 8];

const Icon = ({ d }: { d: string }) => (
  <svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d={d} fill="currentColor" /></svg>
);
const I = {
  play: 'M4 2.5v11l9.5-5.5z',
  pause: 'M3.5 2.5h3v11h-3zM9.5 2.5h3v11h-3z',
  start: 'M2.5 2.5h2v11h-2zM14 2.5v11L6 8z',
  back: 'M10.5 3 5 8l5.5 5z',
  fwd: 'M5.5 3 11 8l-5.5 5z',
  end: 'M11.5 2.5h2v11h-2zM2 2.5v11L10 8z',
};

function IconBtn({ label, onClick, children }: { label: string; onClick: () => void; children: ReactNode }) {
  return <button className="icon-btn" onClick={onClick} aria-label={label} title={label}>{children}</button>;
}

export function Timeline({ info, t, playing, speed, onPlay, onPause, onSeek, onStep, onSpeed, onReset, onRunToEnd }: Props) {
  const H = info.horizonMs;
  const now = Math.min(Math.max(0, t), H);
  return (
    <section className="timeline" aria-label="Timeline">
      <div className="transport">
        {playing
          ? <button className="play" onClick={onPause} aria-keyshortcuts="Space" aria-label="Pause"><Icon d={I.pause} /> Pause</button>
          : <button className="play" onClick={onPlay} aria-keyshortcuts="Space" aria-label={now >= H ? 'Replay' : 'Play'}><Icon d={I.play} /> {now >= H ? 'Replay' : 'Play'}</button>}
        <div className="icon-group">
          <IconBtn label="Back to start" onClick={onReset}><Icon d={I.start} /></IconBtn>
          <IconBtn label="Back 100 ms" onClick={() => onStep(-100)}><Icon d={I.back} /></IconBtn>
          <IconBtn label="Forward 100 ms" onClick={() => onStep(100)}><Icon d={I.fwd} /></IconBtn>
          <IconBtn label="Jump to end" onClick={onRunToEnd}><Icon d={I.end} /></IconBtn>
        </div>
        <label className="speed">
          <span className="sr-only">Speed</span>
          <select value={speed} onChange={(e) => onSpeed(Number(e.target.value))}>
            {SPEEDS.map((s) => <option key={s} value={s}>{s}x</option>)}
          </select>
        </label>
        <span className="num clock">{clock(now)}<span className="faint"> / {clock(H)}</span></span>
      </div>
      <div className="track">
        {info.phases.map((p, i) => (
          <div key={i} className="band" title={`Traffic surge x${p.multiplier}, ${p.startMs / 1000}-${p.endMs / 1000} s`}
            style={{ left: `${(p.startMs / H) * 100}%`, width: `${((p.endMs - p.startMs) / H) * 100}%` }} />
        ))}
        {info.capacityEvents.map((e, i) => (
          <div key={i} className="ev" title={`${e.workers} workers from ${e.atMs / 1000} s`} style={{ left: `${(e.atMs / H) * 100}%` }} />
        ))}
        <input type="range" min={0} max={H} step={10} value={now} aria-label="Virtual time (ms)"
          onChange={(e) => onSeek(Number(e.target.value))}
          onKeyDown={(e) => {
            if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
              e.preventDefault();
              onStep((e.key === 'ArrowLeft' ? -1 : 1) * (e.shiftKey ? 1000 : 100));
            }
          }} />
      </div>
      <div className="legend">
        <span><i className="sw-surge" /> surge</span>
        <span><i className="sw-cap" /> capacity change</span>
      </div>
    </section>
  );
}
