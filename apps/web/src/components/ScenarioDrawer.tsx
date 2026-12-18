import { useState } from 'react';
import { PRESETS } from '../engine/abi';
import type { Invalid } from '../engine/useEngine';
import type { ScenarioInfo } from '../engine/protocol';
import type { Settings } from '../settings';
import { DEFAULT_SETTINGS } from '../settings';

interface Props {
  settings: Settings;
  info: ScenarioInfo | null;
  invalid: Invalid | null;
  onApply: (s: Settings) => void;
}

export function ScenarioDrawer({ settings, info, invalid, onApply }: Props) {
  const [draft, setDraft] = useState<Settings>(settings);
  const set = <K extends keyof Settings>(k: K, v: Settings[K]) => setDraft((d) => ({ ...d, [k]: v }));
  const num = (v: string, fallback: number) => (v === '' || Number.isNaN(Number(v)) ? fallback : Number(v));
  return (
    <section className="drawer" aria-label="Scenario settings">
      <div className="grid">
        <label className="field">Scenario
          <select value={draft.preset} onChange={(e) => setDraft({ ...draft, preset: Number(e.target.value), workers: null, queueCapacity: null, surges: [] })}>
            {PRESETS.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
          </select>
        </label>
        <label className="field">Seed
          <input type="number" min={0} value={draft.seed} onChange={(e) => set('seed', Math.max(0, Math.floor(num(e.target.value, 42))))} />
        </label>
        <label className="field">Lanes
          <select value={draft.policies.length} onChange={(e) => set('policies', Number(e.target.value) === 4 ? [0, 2, 3, 4] : [0, 4])}>
            <option value={2}>2 policies</option>
            <option value={4}>4 policies</option>
          </select>
        </label>
        <label className="field">Load (x preset rates)
          <select value={draft.loadPermille} onChange={(e) => set('loadPermille', Number(e.target.value))}>
            {[500, 700, 1000, 1500, 2000, 3000].map((v) => <option key={v} value={v}>x{v / 1000}</option>)}
          </select>
        </label>
        <label className="field">Workers
          <input type="number" min={1} max={32} placeholder={info ? String(info.workers) : ''} value={draft.workers ?? ''}
            onChange={(e) => set('workers', e.target.value === '' ? null : num(e.target.value, 4))} />
        </label>
        <label className="field">Queue capacity
          <input type="number" min={1} max={8192} placeholder={info ? String(info.queueCapacity) : ''} value={draft.queueCapacity ?? ''}
            onChange={(e) => set('queueCapacity', e.target.value === '' ? null : num(e.target.value, 64))} />
        </label>
        <label className="field">Duration (s)
          <input type="number" min={1} max={3600} placeholder={info ? String(info.horizonMs / 1000) : ''} value={draft.horizonSec ?? ''}
            onChange={(e) => set('horizonSec', e.target.value === '' ? null : num(e.target.value, 60))} />
        </label>
        <label className="field">SurgeQ mode
          <select value={draft.fullMode ? 1 : 0} onChange={(e) => set('fullMode', e.target.value === '1')}>
            <option value={1}>Full (evict, predicted expiry)</option>
            <option value={0}>Selection-only (same drop rules)</option>
          </select>
        </label>
        <label className="field">Aging alpha (per ms)
          <input type="number" min={0} max={100000} value={draft.alpha} onChange={(e) => set('alpha', Math.max(0, Math.floor(num(e.target.value, 4))))} />
        </label>
        <label className="field">Urgency window (ms)
          <input type="number" min={0} max={10000} value={draft.urgencyWindowMs} onChange={(e) => set('urgencyWindowMs', Math.max(0, Math.floor(num(e.target.value, 100))))} />
        </label>
      </div>
      {invalid && (
        <div className="error" role="alert">
          Can't run this scenario: <b>{invalid.field}{invalid.index >= 0 ? ` [${invalid.index + 1}]` : ''}</b>: {invalid.message}
        </div>
      )}
      <div className="row" style={{ marginTop: 12 }}>
        <button className="btn primary" onClick={() => onApply(draft)}>Apply and reset</button>
        <button className="btn" onClick={() => { setDraft({ ...DEFAULT_SETTINGS, preset: draft.preset }); }}>Defaults</button>
        <span className="notice">{PRESETS[draft.preset].blurb} All data is synthetic.
          {info && <> Expected arrivals: <span className="num">{info.expectedArrivals.toLocaleString('en-US')}</span>.</>}</span>
      </div>
    </section>
  );
}
