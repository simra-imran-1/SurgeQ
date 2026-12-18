// Arena settings: what the user chose. Converted to a ScenarioSpec for the
// engine; also saved locally and encoded into share links.
import type { Override, PolicyId } from './engine/abi';
import { Field } from './engine/abi';
import type { ScenarioSpec } from './engine/protocol';

export interface Settings {
  v: 1;
  preset: number;
  seed: number;
  policies: PolicyId[];
  fullMode: boolean;
  alpha: number;
  urgencyWindowMs: number;
  workers: number | null;        // null = preset default
  queueCapacity: number | null;
  loadPermille: number;
  horizonSec: number | null;
  surges: { startMs: number; endMs: number; multiplierPermille: number }[];
}

export const DEFAULT_SETTINGS: Settings = {
  v: 1, preset: 0, seed: 42, policies: [0, 4], fullMode: true, alpha: 4, urgencyWindowMs: 100,
  workers: null, queueCapacity: null, loadPermille: 1000, horizonSec: null, surges: [],
};

export function toSpec(s: Settings): ScenarioSpec {
  const o: Override[] = [
    { field: Field.SEED, index: 0, value: s.seed },
    { field: Field.FULL_MODE, index: 0, value: s.fullMode ? 1 : 0 },
    { field: Field.ALPHA, index: 0, value: s.alpha },
    { field: Field.URGENCY_WINDOW_MS, index: 0, value: s.urgencyWindowMs },
  ];
  if (s.workers !== null) o.push({ field: Field.WORKERS, index: 0, value: s.workers });
  if (s.queueCapacity !== null) o.push({ field: Field.QUEUE_CAPACITY, index: 0, value: s.queueCapacity });
  if (s.horizonSec !== null) o.push({ field: Field.HORIZON_MS, index: 0, value: s.horizonSec * 1000 });
  return { preset: s.preset, overrides: o, policies: s.policies, loadPermille: s.loadPermille, extraPhases: s.surges };
}

const KEY = 'surgeq.settings.v1';

function sanitize(x: unknown): Settings | null {
  if (!x || typeof x !== 'object') return null;
  const s = { ...DEFAULT_SETTINGS, ...(x as Partial<Settings>) };
  if (s.v !== 1 || ![0, 1, 2].includes(s.preset)) return null;
  if (!Array.isArray(s.policies) || ![2, 4].includes(s.policies.length) || s.policies.some((p) => ![0, 1, 2, 3, 4].includes(p))) return null;
  if (!Number.isSafeInteger(s.seed) || s.seed < 0) return null;
  if (!Array.isArray(s.surges) || s.surges.length > 4) return null;
  return s;
}

export function loadSettings(): Settings {
  const fromUrl = readShareHash();
  if (fromUrl) return fromUrl;
  try {
    const raw = localStorage.getItem(KEY);
    return (raw && sanitize(JSON.parse(raw))) || DEFAULT_SETTINGS;
  } catch {
    return DEFAULT_SETTINGS;
  }
}

export function saveSettings(s: Settings) {
  try { localStorage.setItem(KEY, JSON.stringify(s)); } catch { /* private mode: ignore */ }
}

export function shareUrl(s: Settings): string {
  const json = JSON.stringify(s);
  const b64 = btoa(json).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
  return `${location.origin}${location.pathname}#/arena?s=${b64}`;
}

function readShareHash(): Settings | null {
  const m = location.hash.match(/[?&]s=([A-Za-z0-9_-]+)/);
  if (!m || m[1].length > 2000) return null;
  try {
    const json = atob(m[1].replace(/-/g, '+').replace(/_/g, '/'));
    return sanitize(JSON.parse(json));
  } catch {
    return null;
  }
}
