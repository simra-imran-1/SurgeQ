// Two-series chart per lane: value delivered so far (%) and queue depth.
import type { SeriesPoint } from '../engine/abi';

interface Props { points: SeriesPoint[]; horizonMs: number; queueCapacity: number; now: number }

export function Sparkline({ points, horizonMs, queueCapacity, now }: Props) {
  const W = 600, H = 64;
  if (points.length < 2) return <svg className="spark" viewBox={`0 0 ${W} ${H}`} aria-hidden="true" />;
  const x = (t: number) => (t / horizonMs) * W;
  const depthY = (d: number) => H - 2 - (Math.min(d, queueCapacity) / queueCapacity) * (H - 6);
  const valueY = (p: SeriesPoint) => {
    const v = p.eligibleValue > 0 ? p.onTimeValue / p.eligibleValue : 1;
    return H - 2 - v * (H - 6);
  };
  const path = (f: (p: SeriesPoint) => number) =>
    points.map((p, i) => `${i ? 'L' : 'M'}${x(p.time).toFixed(1)},${f(p).toFixed(1)}`).join('');
  const depthArea = `${path((p) => depthY(p.depth))}L${x(points[points.length - 1].time)},${H}L0,${H}Z`;
  return (
    <svg className="spark" viewBox={`0 0 ${W} ${H}`} preserveAspectRatio="none" role="img"
      aria-label="Queue depth (orange area) and cumulative value delivered (mint line) over time">
      <path d={depthArea} fill="rgba(255,75,31,0.28)" />
      <path d={path(valueY)} fill="none" stroke="var(--good)" strokeWidth={1.6} vectorEffect="non-scaling-stroke" />
      <line x1={x(now)} x2={x(now)} y1={0} y2={H} stroke="#55555c" strokeDasharray="2 3" vectorEffect="non-scaling-stroke" />
    </svg>
  );
}
