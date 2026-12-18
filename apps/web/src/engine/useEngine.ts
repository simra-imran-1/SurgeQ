// React hook around the engine Worker: loading, playback clock, seeking.
import { useCallback, useEffect, useRef, useState } from 'react';
import type { Frame, JobRecord, SeriesPoint } from './abi';
import type { FromWorker, ScenarioInfo, ScenarioSpec, ToWorker } from './protocol';

export type EngineStatus = 'booting' | 'ready' | 'fatal';

export interface Invalid { field: string; index: number; message: string }

export interface EngineState {
  status: EngineStatus;
  fatal: string | null;
  invalid: Invalid | null;
  info: ScenarioInfo | null;
  frames: Frame[];
  series: SeriesPoint[][];
  resultHashes: string[];
  t: number;
  playing: boolean;
  speed: number;
  job: JobRecord[] | null;
  rerunCount: number;
}

const initial: EngineState = {
  status: 'booting', fatal: null, invalid: null, info: null, frames: [], series: [], resultHashes: [],
  t: 0, playing: false, speed: 1, job: null, rerunCount: 0,
};

export function useEngine() {
  const [state, setState] = useState<EngineState>(initial);
  const worker = useRef<Worker | null>(null);
  const runId = useRef(0);
  const seq = useRef(0);
  const lastAppliedSeq = useRef(-1);
  const inFlight = useRef(false);
  const pendingTarget = useRef<number | null>(null);
  const clock = useRef({ t: 0, playing: false, speed: 1, horizon: 0, last: 0 });

  const send = useCallback((m: ToWorker) => worker.current?.postMessage(m), []);

  const requestSeek = useCallback((t: number) => {
    const target = Math.max(0, Math.min(clock.current.horizon, Math.round(t)));
    if (inFlight.current) {
      pendingTarget.current = target; // coalesce: only the latest target matters
      return;
    }
    inFlight.current = true;
    send({ type: 'seek', runId: runId.current, seq: ++seq.current, t: target });
  }, [send]);

  useEffect(() => {
    const w = new Worker(new URL('./worker.ts', import.meta.url), { type: 'module' });
    worker.current = w;
    w.onmessage = (ev: MessageEvent<FromWorker>) => {
      const m = ev.data;
      switch (m.type) {
        case 'ready':
          setState((s) => ({ ...s, status: 'ready' }));
          break;
        case 'fatal':
          setState((s) => ({ ...s, status: 'fatal', fatal: m.message, playing: false }));
          clock.current.playing = false;
          break;
        case 'invalid':
          if (m.runId !== runId.current) return;
          setState((s) => ({ ...s, invalid: { field: m.field, index: m.index, message: m.message } }));
          break;
        case 'loaded':
          if (m.runId !== runId.current) return;
          clock.current.horizon = m.info.horizonMs;
          clock.current.t = 0;
          setState((s) => ({ ...s, info: m.info, invalid: null, frames: [], series: m.info ? [] : s.series, t: 0, job: null }));
          break;
        case 'frames': {
          if (m.runId !== runId.current) return;
          if (m.seq !== 0) inFlight.current = false;
          if (m.seq < lastAppliedSeq.current) return; // stale
          lastAppliedSeq.current = m.seq;
          setState((s) => {
            const fresh = m.rerun || s.series.length !== m.series.length;
            const series = m.series.map((pts, lane) => (fresh ? pts : (s.series[lane] ?? []).concat(pts)));
            const finished = m.frames.length > 0 && m.frames[0].finished;
            if (finished) clock.current.playing = false;
            return {
              ...s, frames: m.frames, series, t: m.t, resultHashes: m.resultHashes,
              playing: finished ? false : s.playing, rerunCount: s.rerunCount + (m.rerun ? 1 : 0),
            };
          });
          if (pendingTarget.current !== null) {
            const t = pendingTarget.current;
            pendingTarget.current = null;
            requestSeek(t);
          }
          break;
        }
        case 'job':
          if (m.runId !== runId.current) return;
          setState((s) => ({ ...s, job: m.records }));
          break;
      }
    };
    w.onerror = (e) => setState((s) => ({ ...s, status: 'fatal', fatal: `Worker error: ${e.message}` }));
    w.postMessage({ type: 'init', wasmUrl: new URL('wasm/surgeq.mjs', document.baseURI).href } satisfies ToWorker);
    return () => w.terminate(); // stop the engine on teardown
  }, [requestSeek]);

  // Playback clock: advances virtual time by real time x speed.
  useEffect(() => {
    let raf = 0;
    const tick = (now: number) => {
      const c = clock.current;
      if (c.playing) {
        const dt = c.last ? Math.min(100, now - c.last) : 0;
        c.t = Math.min(c.horizon, c.t + dt * c.speed);
        if (!inFlight.current) requestSeek(c.t);
        if (c.t >= c.horizon) {
          c.playing = false;
          setState((s) => ({ ...s, playing: false }));
        }
      }
      c.last = now;
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [requestSeek]);

  const load = useCallback((spec: ScenarioSpec) => {
    runId.current += 1;
    seq.current = 0;
    lastAppliedSeq.current = -1;
    inFlight.current = false;
    pendingTarget.current = null;
    clock.current.playing = false;
    clock.current.t = 0;
    setState((s) => ({ ...s, playing: false, frames: [], series: [], invalid: null, job: null }));
    send({ type: 'load', runId: runId.current, spec });
  }, [send]);

  const play = useCallback(() => {
    const c = clock.current;
    if (c.t >= c.horizon) { c.t = 0; requestSeek(0); }
    c.playing = true;
    c.last = 0;
    setState((s) => ({ ...s, playing: true }));
  }, [requestSeek]);

  const pause = useCallback(() => {
    clock.current.playing = false;
    setState((s) => ({ ...s, playing: false }));
  }, []);

  const seek = useCallback((t: number) => {
    clock.current.t = Math.max(0, Math.min(clock.current.horizon, t));
    requestSeek(clock.current.t);
  }, [requestSeek]);

  const step = useCallback((dt: number) => seek(clock.current.t + dt), [seek]);

  const setSpeed = useCallback((speed: number) => {
    clock.current.speed = speed;
    setState((s) => ({ ...s, speed }));
  }, []);

  const inspect = useCallback((id: number | null) => {
    if (id === null) { setState((s) => ({ ...s, job: null })); return; }
    send({ type: 'job', runId: runId.current, seq: ++seq.current, id });
  }, [send]);

  return { state, load, play, pause, seek, step, setSpeed, inspect, clock };
}
