// Class glyphs: critical = orange circle, protected = blue-white triangle,
// lowest-value class = grey square, everything else = white diamond.
import type { ClassInfo } from '../engine/abi';
import { ClassFlag } from '../engine/abi';

export type GlyphKind = 'critical' | 'protected' | 'low' | 'normal';

export function glyphKind(classes: ClassInfo[], cls: number): GlyphKind {
  const c = classes[cls];
  if (!c) return 'normal';
  if (c.flags & ClassFlag.PROTECTED) return 'protected';
  if (c.flags & ClassFlag.CRITICAL) return 'critical';
  const minValue = Math.min(...classes.map((k) => k.value));
  if (c.value === minValue && classes.length > 1) return 'low';
  return 'normal';
}

const COLORS: Record<GlyphKind, string> = {
  critical: 'var(--accent)', protected: 'var(--protected)', low: '#7a7a7a', normal: '#ffffff',
};

export function GlyphShape({ kind, size = 12, x = 0, y = 0, ring = false }: { kind: GlyphKind; size?: number; x?: number; y?: number; ring?: boolean }) {
  const r = size / 2;
  const fill = COLORS[kind];
  const stroke = ring ? 'var(--hot)' : 'none';
  const sw = ring ? 2 : 0;
  switch (kind) {
    case 'critical':
      return <circle cx={x} cy={y} r={r * 0.9} fill={fill} stroke={stroke} strokeWidth={sw} />;
    case 'protected':
      return <polygon points={`${x},${y - r} ${x + r},${y + r * 0.8} ${x - r},${y + r * 0.8}`} fill={fill} stroke={stroke} strokeWidth={sw} />;
    case 'low':
      return <rect x={x - r * 0.75} y={y - r * 0.75} width={r * 1.5} height={r * 1.5} fill={fill} stroke={stroke} strokeWidth={sw} />;
    default:
      return <polygon points={`${x},${y - r} ${x + r},${y} ${x},${y + r} ${x - r},${y}`} fill={fill} stroke={stroke} strokeWidth={sw} />;
  }
}

export function Glyph({ classes, cls, size = 12 }: { classes: ClassInfo[]; cls: number; size?: number }) {
  return (
    <svg width={size + 2} height={size + 2} viewBox={`${-size / 2 - 1} ${-size / 2 - 1} ${size + 2} ${size + 2}`} aria-hidden="true">
      <GlyphShape kind={glyphKind(classes, cls)} size={size} />
    </svg>
  );
}
