import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { PolicyId } from '../engine/abi';
import { POLICIES, PRESETS } from '../engine/abi';
import { useEngine } from '../engine/useEngine';
import type { Settings } from '../settings';
import { loadSettings, saveSettings, toSpec } from '../settings';
import { EventFeed } from './EventFeed';
import { HeapXray } from './HeapXray';
import { Inspector } from './Inspector';
import { Lane } from './Lane';
import { ScenarioDrawer } from './ScenarioDrawer';
import { Timeline } from './Timeline';
import { captions } from '../explain';

export function Arena() {
  const { state, load, play, pause, seek, step, setSpeed, inspect } = useEngine();
  const [settings, setSettings] = useState<Settings>(() => loadSettings());
  const [editing, setEditing] = useState(false);
  const [selected, setSelected] = useState<number | null>(null);
  const [focusLane, setFocusLane] = useState<number | null>(null);
  const [toast, setToast] = useState<string | null>(null);
  const [tab, setTab] = useState<'heap' | 'job' | 'events'>('heap');
  const [explain, setExplain] = useState<boolean>(() => { try { return localStorage.getItem('surgeq.explain') !== '0'; } catch { return true; } });
  const setExplainSaved = useCallback((on: boolean) => {
    setExplain(on);
    try { localStorage.setItem('surgeq.explain', on ? '1' : '0'); } catch { /* private mode */ }
  }, []);
  const resumeAt = useRef<number | null>(null);

  const apply = useCallback((s: Settings, keepTime = false) => {
    resumeAt.current = keepTime ? state.t : null;
    setSettings(s);
    saveSettings(s);
    setSelected(null);
    load(toSpec(s));
  }, [load, state.t]);

  // Load once the engine is up.
  useEffect(() => {
    if (state.status === 'ready' && !state.info) load(toSpec(settings));
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [state.status]);

  // After a reload that should keep the playhead (policy change, surge), seek back to it.
  useEffect(() => {
    if (state.info && resumeAt.current !== null) {
      const t = resumeAt.current;
      resumeAt.current = null;
      seek(t);
    }
  }, [state.info, seek]);

  // Keep the inspector live while time moves.
  useEffect(() => {
    if (selected !== null) inspect(selected);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [state.t, selected]);

  const onInspect = useCallback((id: number) => { setSelected(id); setTab('job'); }, []);

  const setPolicy = (lane: number, p: PolicyId) => {
    const policies = settings.policies.slice() as PolicyId[];
    policies[lane] = p;
    apply({ ...settings, policies }, true);
  };

  const info = state.info;
  const surgeBlocked = useMemo(() => {
    if (!info) return true;
    const end = state.t + 10000;
    return state.t >= info.horizonMs || info.phases.length >= 8 || info.phases.some((p) => state.t < p.endMs && end > p.startMs);
  }, [info, state.t]);

  const surge = useCallback(() => {
    if (!info || surgeBlocked) {
      setToast('A surge is already running here.');
      return;
    }
    const start = Math.round(state.t / 10) * 10;
    const s = { ...settings, surges: [...settings.surges, { startMs: start, endMs: Math.min(info.horizonMs, start + 10000), multiplierPermille: 4000 }] };
    apply(s, true);
    setToast(`Surge x4 added at ${(start / 1000).toFixed(1)} s`);
  }, [info, surgeBlocked, settings, state.t, apply]);

  // Keyboard: Space/P play-pause, S surge (not while typing).
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement)?.tagName;
      if (tag === 'INPUT' || tag === 'SELECT' || tag === 'TEXTAREA' || e.metaKey || e.ctrlKey || e.altKey) return;
      if (e.key === ' ' || e.key === 'p' || e.key === 'P') {
        if (tag === 'BUTTON' && e.key === ' ') return;
        e.preventDefault();
        if (state.playing) pause(); else play();
      } else if (e.key === 's' || e.key === 'S') {
        surge();
      } else if (e.key === 'e' || e.key === 'E') {
        setExplainSaved(!explain);
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [state.playing, play, pause, surge, explain, setExplainSaved]);

  useEffect(() => {
    if (!toast) return;
    const id = setTimeout(() => setToast(null), 4000);
    return () => clearTimeout(id);
  }, [toast]);

  if (state.status === 'fatal') {
    return <div className="boot"><div><h2>Engine failed to start</h2><p className="error">{state.fatal}</p>
      <p className="muted">This page needs WebAssembly and module Workers (current Chrome, Edge or Firefox on desktop).</p></div></div>;
  }
  if (state.status === 'booting' || !info) {
    return <div className="boot">{state.invalid
      ? <div className="error">Invalid scenario: {state.invalid.field}: {state.invalid.message}
        <div><button className="btn" onClick={() => apply({ ...settings, workers: null, queueCapacity: null, horizonSec: null, surges: [] })}>Reset settings</button></div></div>
      : 'Loading the engine…'}</div>;
  }

  const frames = state.frames;
  const surgeqLane = settings.policies.indexOf(4);
  const xrayLane = focusLane !== null && focusLane < settings.policies.length ? focusLane : (surgeqLane >= 0 ? surgeqLane : settings.policies.length - 1);
  // Headline comparison (D7): best lane vs each other lane, in percentage points.
  const best = frames.length ? frames.reduce((b, f, i) => (f.valuePpm > frames[b].valuePpm ? i : b), 0) : 0;
  const started = frames.length > 1 && frames[best].eligibleValue > 0;
  const surging = info.phases.some((p) => state.t >= p.startMs && state.t < p.endMs);

  return (
    <div className="arena">
      <div className="mobile-note">
        <h1>Open SurgeQ on a laptop</h1>
        <p className="muted">The simulator shows several queues side by side and needs a wider screen. The home page and How it works read fine here.</p>
        <a className="btn primary lg" href="#/">Back to home</a>
      </div>
      <div className="arena-body">
        <div className="arena-head">
          <h1>{PRESETS[settings.preset].name}</h1>
          <span className="spacer" />
          <button className="btn hot" onClick={surge} disabled={surgeBlocked} aria-keyshortcuts="S" title="Add a x4 traffic surge for 10 s at the current time (S)">Surge</button>
          <button className="btn" onClick={() => setEditing((e) => !e)} aria-expanded={editing}>{editing ? 'Close' : 'Settings'}</button>
        </div>
        {editing && <ScenarioDrawer key={JSON.stringify(settings)} settings={settings} info={info} invalid={state.invalid} onApply={(s) => { apply(s); }} />}
        {!editing && state.invalid && <div className="error" role="alert">Invalid: {state.invalid.field}: {state.invalid.message}</div>}
        {toast && <div className="toast" role="status">{toast}</div>}

        <section className="compare" aria-label="Comparison" aria-live="off">
          {started ? (
            <>
              <span className="who-best">{POLICIES[settings.policies[best]]}</span>
              <span className="muted">keeps more value than</span>
              {frames.map((f, i) => i === best ? null : (
                <span key={i} className="vs">
                  <span>{POLICIES[settings.policies[i]]}</span>
                  <span className="gap">+{((frames[best].valuePpm - f.valuePpm) / 10000).toFixed(1)} pp</span>
                </span>
              ))}
            </>
          ) : <span className="muted">Every lane gets exactly the same traffic. Press Play and watch where they split.</span>}
        </section>

        <div className={`lanes n${settings.policies.length}`}>
          {settings.policies.map((p, lane) => (
            <Lane key={lane} lane={lane} frame={frames[lane]} series={state.series[lane] ?? []} classes={info.classes}
              horizonMs={info.horizonMs} queueCapacity={info.queueCapacity} policy={p}
              captions={explain ? captions(frames[lane], info.classes) : null} surging={surging}
              onPolicy={(np) => setPolicy(lane, np)} onInspect={onInspect} selected={selected} />
          ))}
        </div>

        <section className="panel tabs-panel">
          <div className="tabbar">
            <div role="tablist" aria-label="Inspect" className="tabs">
              {([['heap', 'Heap X-ray'], ['job', 'Job inspector'], ['events', 'Events']] as const).map(([id, label]) => (
                <button key={id} role="tab" aria-selected={tab === id} onClick={() => setTab(id)}>{label}</button>
              ))}
            </div>
            {tab !== 'job' && settings.policies.length > 1 && (
              <div className="seg" role="group" aria-label="Lane to show">
                {settings.policies.map((p, i) => (
                  <button key={i} aria-pressed={xrayLane === i} onClick={() => setFocusLane(i)}>{POLICIES[p]}</button>
                ))}
              </div>
            )}
          </div>
          <div role="tabpanel">
            {tab === 'heap' && <HeapXray frame={frames[xrayLane]} classes={info.classes} onInspect={onInspect} selected={selected} />}
            {tab === 'job' && <Inspector records={selected === null ? null : state.job} classes={info.classes} policies={settings.policies}
              onClose={() => { setSelected(null); inspect(null); }} />}
            {tab === 'events' && <EventFeed frame={frames[xrayLane]} classes={info.classes} onInspect={onInspect} />}
          </div>
        </section>

        <Timeline info={info} t={state.t} playing={state.playing} speed={state.speed} explain={explain} onExplain={setExplainSaved}
          onPlay={play} onPause={pause} onSeek={seek} onStep={step} onSpeed={setSpeed}
          onReset={() => { pause(); seek(0); }} onRunToEnd={() => { pause(); seek(info.horizonMs); }} />
      </div>
    </div>
  );
}
