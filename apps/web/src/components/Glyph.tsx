// Job tokens: one rounded square for every job, colored by kind: critical = orange,
// protected = blue, lowest-value class = dim grey, everything else = off-white.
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

export const GLYPH_COLORS: Record<GlyphKind, string> = {
  critical: 'var(--accent)', protected: 'var(--protected)', low: '#6b6963', normal: '#ecebe6',
};

/** Every job is the same rounded token; only its color says which kind of job it is. */
export function GlyphShape({ kind, size = 12, x = 0, y = 0, ring = false }: { kind: GlyphKind; size?: number; x?: number; y?: number; ring?: boolean }) {
  const s = size * 0.9;
  return (
    <rect x={x - s / 2} y={y - s / 2} width={s} height={s} rx={Math.min(2, s * 0.2)} fill={GLYPH_COLORS[kind]}
      stroke={ring ? 'var(--hot)' : 'none'} strokeWidth={ring ? 2 : 0} />
  );
}

export function Glyph({ classes, cls, size = 12 }: { classes: ClassInfo[]; cls: number; size?: number }) {
  return (
    <svg width={size + 2} height={size + 2} viewBox={`${-size / 2 - 1} ${-size / 2 - 1} ${size + 2} ${size + 2}`} aria-hidden="true">
      <GlyphShape kind={glyphKind(classes, cls)} size={size} />
    </svg>
  );
}
