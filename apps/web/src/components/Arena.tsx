import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import type { PolicyId } from '../engine/abi';
import { POLICIES, PRESETS } from '../engine/abi';
import { useEngine } from '../engine/useEngine';
import type { Settings } from '../settings';
import { loadSettings, saveSettings, shareUrl, toSpec } from '../settings';
import { EventFeed } from './EventFeed';
import { HeapXray } from './HeapXray';
import { Inspector } from './Inspector';
import { Lane } from './Lane';
import { ScenarioDrawer } from './ScenarioDrawer';
import { Timeline } from './Timeline';

export function Arena() {
  const { state, load, play, pause, seek, step, setSpeed, inspect } = useEngine();
  const [settings, setSettings] = useState<Settings>(() => loadSettings());
  const [editing, setEditing] = useState(false);
  const [selected, setSelected] = useState<number | null>(null);
  const [focusLane, setFocusLane] = useState<number | null>(null);
  const [toast, setToast] = useState<string | null>(null);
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

  const onInspect = useCallback((id: number) => setSelected(id), []);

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
      setToast('A surge is already running here (surges cannot overlap).');
      return;
    }
    const start = Math.round(state.t / 10) * 10;
    const s = { ...settings, surges: [...settings.surges, { startMs: start, endMs: Math.min(info.horizonMs, start + 10000), multiplierPermille: 4000 }] };
    apply(s, true);
    setToast(`Surge x4 for 10 s from ${(start / 1000).toFixed(1)} s, applied to every lane at the same virtual time.`);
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
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [state.playing, play, pause, surge]);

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
  const four = settings.policies.length === 4;
  const surgeqLane = settings.policies.indexOf(4);
  const xrayLane = focusLane ?? (surgeqLane >= 0 ? surgeqLane : settings.policies.length - 1);
  // Headline comparison (D7): best lane vs each other lane, in percentage points.
  const best = frames.length ? frames.reduce((b, f, i) => (f.valuePpm > frames[b].valuePpm ? i : b), 0) : 0;

  return (
    <>
      <div className="arena-head">
        <h1>{PRESETS[settings.preset].name}</h1>
        <span className="pill sim">Simulation · synthetic data</span>
        <span className="muted num" title={`trace hash ${info.traceHash}`}>seed {info.seed} · {info.workers} workers · queue {info.queueCapacity} · {info.traceSize.toLocaleString('en-US')} arrivals</span>
        <span className="spacer" />
        <button className="btn hot" onClick={surge} disabled={surgeBlocked} aria-keyshortcuts="S" title="Add a x4 traffic surge for 10 s at the current time (S)">SURGE</button>
        <button className="btn" onClick={() => setEditing((e) => !e)} aria-expanded={editing}>{editing ? 'Close settings' : 'Edit scenario'}</button>
        <button className="btn" onClick={async () => {
          const url = shareUrl(settings);
          try { await navigator.clipboard.writeText(url); setToast('Share link copied: it holds the settings and seed, no data.'); }
          catch { setToast(url); }
        }}>Share</button>
      </div>
      {editing && <ScenarioDrawer key={JSON.stringify(settings)} settings={settings} info={info} invalid={state.invalid} onApply={(s) => { apply(s); }} />}
      {!editing && state.invalid && <div className="error" role="alert">Invalid: {state.invalid.field}: {state.invalid.message}</div>}
      {toast && <div className="notice" role="status" style={{ marginTop: 10 }}>{toast}</div>}

      <div className={`lanes ${four ? 'four' : 'two'}`}>
        {settings.policies.map((p, lane) => (
          <Lane key={lane} lane={lane} frame={frames[lane]} series={state.series[lane] ?? []} classes={info.classes}
            horizonMs={info.horizonMs} queueCapacity={info.queueCapacity} policy={p}
            onPolicy={(np) => setPolicy(lane, np)} onInspect={onInspect} selected={selected} />
        ))}
      </div>

      {frames.length > 1 && (
        <section className="compare" aria-label="Comparison">
          <span className="muted">Value delivered, gap vs <b style={{ color: 'var(--fg)' }}>{POLICIES[settings.policies[best]]}</b>:</span>
          {frames.map((f, i) => i === best ? null : (
            <span key={i}>
              <span className="muted">{POLICIES[settings.policies[i]]} </span>
              <span className={`gap ${f.valuePpm < frames[best].valuePpm ? 'neg' : 'pos'}`}>
                {((f.valuePpm - frames[best].valuePpm) / 10000).toFixed(1)} pp
              </span>
            </span>
          ))}
          <span className="muted" style={{ marginLeft: 'auto', fontSize: 12 }}>
            offered {frames[0].offered.toLocaleString('en-US')} · same trace for every lane ({info.traceHash.slice(0, 8)})
          </span>
        </section>
      )}

      <Timeline info={info} t={state.t} playing={state.playing} speed={state.speed}
        onPlay={play} onPause={pause} onSeek={seek} onStep={step} onSpeed={setSpeed}
        onReset={() => { pause(); seek(0); }} onRunToEnd={() => { pause(); seek(info.horizonMs); }} />

      <div className="row" style={{ marginTop: 14, fontSize: 12 }}>
        <span className="muted">Heap X-ray and events for:</span>
        {settings.policies.map((p, i) => (
          <button key={i} className="btn small" aria-pressed={xrayLane === i}
            style={xrayLane === i ? { borderColor: 'var(--accent)' } : undefined} onClick={() => setFocusLane(i)}>
            {POLICIES[p]}
          </button>
        ))}
      </div>
      <div className="bottom">
        <HeapXray frame={frames[xrayLane]} classes={info.classes} onInspect={onInspect} selected={selected} />
        <Inspector records={selected === null ? null : state.job} classes={info.classes} policies={settings.policies}
          onClose={() => { setSelected(null); inspect(null); }} />
        <EventFeed frame={frames[xrayLane]} classes={info.classes} onInspect={onInspect} />
      </div>
      <p className="notice">
        * Latency percentiles come from a log-bucket histogram and are approximate upper edges (within 12.5%).
        Value delivered = on-time value ÷ offered value, excluding duplicates and coalesced jobs.
        Every number on this page is computed by the C++ engine compiled to WebAssembly; the UI only draws it.
      </p>
    </>
  );
}
