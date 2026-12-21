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
  const W = 640, levelH = 62, levels = 5;
  const H = levels * levelH + 10;
  const pos = (i: number) => {
    const level = Math.floor(Math.log2(i + 1));
    const first = 2 ** level - 1;
    const slots = 2 ** level;
    return { x: ((i - first + 0.5) / slots) * W, y: 22 + level * levelH };
  };
  const policy = frame ? POLICIES[frame.policy] : '';
  const heapName = !frame ? '' : frame.policy === 0 ? 'Deadline min-heap'
    : frame.policy === 1 ? 'Priority min-heap'
    : frame.policy === 2 ? 'Deadline min-heap'
    : 'Value max-heap';
  return (
    <section className="heap" aria-label={`Heap X-ray: ${policy}`}>
      <div className="muted sub">{heapName} · nodes: value pts, job id</div>
      {frame?.policy === 4 && (
        <div className="row" style={{ fontSize: 12, marginBottom: 6 }}>
          {urgent.length > 0 && <span className="muted">Urgent:</span>}
          {urgent.map((u) => (
            <button key={u.id} className="btn small" onClick={() => onInspect(u.id)}>#{u.id}</button>
          ))}
        </div>
      )}
      <svg viewBox={`0 0 ${W} ${H}`} role="group" aria-label="Heap nodes">
        {main.map((_, i) => {
          if (i === 0) return null;
          const p = pos(i), q = pos(Math.floor((i - 1) / 2));
          return <line key={`l${i}`} x1={q.x} y1={q.y} x2={p.x} y2={p.y} stroke="#57554f" strokeWidth={1.2} />;
        })}
        {main.map((n, i) => {
          const p = pos(i);
          const sel = n.id === selected;
          return (
            <g key={n.id} className="node" transform={`translate(${p.x},${p.y})`} tabIndex={0} role="button"
              aria-label={`Heap index ${i}: job ${n.id}, ${classes[n.cls]?.name ?? ''}`}
              onClick={() => onInspect(n.id)} onKeyDown={(e) => (e.key === 'Enter' || e.key === ' ') && onInspect(n.id)}>
              <rect className="bg" x={-17} y={-15} width={34} height={30} rx={4} fill="#222220" stroke={sel ? 'var(--accent)' : i === 0 ? 'var(--fg)' : '#3a3936'} strokeWidth={sel || i === 0 ? 1.5 : 1} />
              <GlyphShape kind={glyphKind(classes, n.cls)} size={6} x={-9} y={-6} />
              <text x={-3} y={-3.5} fontSize={7.5} fill="var(--fg)" fontFamily="var(--mono)">{classes[n.cls]?.value ?? ''}</text>
              <text y={9} textAnchor="middle" fontSize={7.5} fill="#9c9a92" fontFamily="var(--mono)">#{n.id}</text>
              <text y={-19} textAnchor="middle" fontSize={7.5} fill="#6b6963" fontFamily="var(--mono)">[{i}]</text>
            </g>
          );
        })}
      </svg>
    </section>
  );
}
