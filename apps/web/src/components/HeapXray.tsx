// Draws the selection heap exactly as stored: array index i has children
// 2i+1 and 2i+2. It is a heap, not a sorted tree: only parent-before-child
// order holds.
import type { ClassInfo, Frame } from '../engine/abi';
import { POLICIES } from '../engine/abi';
import { GlyphShape, glyphKind } from './Glyph';

interface Props { frame: Frame | undefined; classes: ClassInfo[]; onInspect: (id: number) => void; selected: number | null }

export function HeapXray({ frame, classes, onInspect, selected }: Props) {
  const urgent = frame?.heap.filter((h) => h.urgent) ?? [];
  const main = frame?.heap.filter((h) => !h.urgent) ?? [];
  const W = 640, levelH = 54, levels = 5;
  const H = levels * levelH + 10;
  const pos = (i: number) => {
    const level = Math.floor(Math.log2(i + 1));
    const first = 2 ** level - 1;
    const slots = 2 ** level;
    return { x: ((i - first + 0.5) / slots) * W, y: 22 + level * levelH };
  };
  const policy = frame ? POLICIES[frame.policy] : '';
  const heapName = !frame ? '' : frame.policy === 0 ? 'FIFO uses a ring buffer; shown: deadline index (min-heap)'
    : frame.policy === 2 ? 'EDF: min-heap by deadline'
    : frame.policy === 1 ? 'Priority: min-heap by (class rank, arrival)'
    : frame.policy === 3 ? 'Density: max-heap by value / estimated service'
    : 'SurgeQ main: max-heap by aged density K = rho − alpha × arrival';
  return (
    <section className="panel heap" aria-label="Heap X-ray">
      <h2>Heap X-ray · {policy}</h2>
      <div className="muted" style={{ fontSize: 12, marginBottom: 6 }}>{heapName}. First {Math.min(31, main.length)} of {frame?.ready ?? 0} ready jobs, in array order.</div>
      {frame?.policy === 4 && (
        <div className="row" style={{ fontSize: 12, marginBottom: 6 }}>
          <span className="muted">Urgent lane (EDF, served first):</span>
          {urgent.length === 0 && <span className="faint">empty</span>}
          {urgent.map((u) => (
            <button key={u.id} className="btn small" onClick={() => onInspect(u.id)}>#{u.id}</button>
          ))}
        </div>
      )}
      <svg viewBox={`0 0 ${W} ${H}`} role="group" aria-label="Heap nodes">
        {main.map((_, i) => {
          if (i === 0) return null;
          const p = pos(i), q = pos(Math.floor((i - 1) / 2));
          return <line key={`l${i}`} x1={q.x} y1={q.y} x2={p.x} y2={p.y} stroke="#333" />;
        })}
        {main.map((n, i) => {
          const p = pos(i);
          const sel = n.id === selected;
          return (
            <g key={n.id} className="node" transform={`translate(${p.x},${p.y})`} tabIndex={0} role="button"
              aria-label={`Heap index ${i}: job ${n.id}, ${classes[n.cls]?.name ?? ''}`}
              onClick={() => onInspect(n.id)} onKeyDown={(e) => (e.key === 'Enter' || e.key === ' ') && onInspect(n.id)}>
              <circle className="bg" r={15} fill="#0b0b0b" stroke={sel ? 'var(--accent)' : i === 0 ? '#fff' : '#3a3a3a'} strokeWidth={sel || i === 0 ? 2 : 1} />
              <GlyphShape kind={glyphKind(classes, n.cls)} size={10} y={-3} />
              <text y={11} textAnchor="middle" fontSize={8} fill="#a0a0a0" fontFamily="var(--mono)">#{n.id}</text>
              <text y={-19} textAnchor="middle" fontSize={8} fill="#5c5c5c" fontFamily="var(--mono)">[{i}]</text>
            </g>
          );
        })}
        {main.length === 0 && <text x={W / 2} y={H / 2} textAnchor="middle" fill="#5c5c5c">no ready jobs</text>}
      </svg>
    </section>
  );
}
