export const pct = (ppm: number, digits = 1) => `${(ppm / 10000).toFixed(digits)}%`;
export const secs = (ms: number) => `${(ms / 1000).toFixed(ms < 10000 ? 2 : 1)} s`;
export const clock = (raw: number) => {
  const ms = Number.isFinite(raw) && raw > 0 ? raw : 0;
  const s = Math.floor(ms / 1000);
  return `${String(Math.floor(s / 60)).padStart(2, '0')}:${String(s % 60).padStart(2, '0')}.${String(Math.floor((ms % 1000) / 100))}`;
};
export const int = (n: number) => n.toLocaleString('en-US');
