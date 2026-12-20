// Small motion helpers. Everything here is skipped when the system asks for reduced motion.
import { useEffect, useLayoutEffect, useRef, useState } from 'react';

export const reducedMotion = () =>
  typeof matchMedia === 'function' && matchMedia('(prefers-reduced-motion: reduce)').matches;

/** Eases a number towards its target over `ms` (ease-out). Jumps on large leaps such as a seek. */
export function useTween(target: number, ms = 220): number {
  const [shown, setShown] = useState(target);
  const from = useRef(target);
  const cur = useRef(target);
  useEffect(() => {
    if (reducedMotion() || !Number.isFinite(target)) { cur.current = target; setShown(target); return; }
    from.current = cur.current;
    const start = performance.now();
    let raf = 0;
    const tick = (now: number) => {
      const k = Math.min(1, (now - start) / ms);
      const e = 1 - (1 - k) ** 3;
      cur.current = from.current + (target - from.current) * e;
      setShown(cur.current);
      if (k < 1) raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [target, ms]);
  return shown;
}

/**
 * FLIP animation for a list of keyed children: each child with a data-key
 * slides from where it was on the previous render to where it is now, and new
 * children fade in. Returns a ref for the container.
 */
export function useFlip<T extends HTMLElement>(deps: unknown) {
  const ref = useRef<T>(null);
  const prev = useRef(new Map<string, DOMRect>());
  useLayoutEffect(() => {
    const el = ref.current;
    if (!el) return;
    const next = new Map<string, DOMRect>();
    const reduce = reducedMotion();
    for (const child of Array.from(el.children) as HTMLElement[]) {
      const key = child.dataset.key;
      if (!key) continue;
      const r = child.getBoundingClientRect();
      next.set(key, r);
      if (reduce) continue;
      const p = prev.current.get(key);
      if (p) {
        const dx = p.left - r.left, dy = p.top - r.top;
        if ((dx || dy) && Math.abs(dx) < 160 && Math.abs(dy) < 4) {
          child.animate([{ transform: `translate(${dx}px, ${dy}px)` }, { transform: 'none' }], { duration: 200, easing: 'cubic-bezier(.2,.8,.2,1)' });
        }
      } else if (prev.current.size) {
        child.animate([{ opacity: 0, transform: 'scale(0.4)' }, { opacity: 1, transform: 'none' }], { duration: 180, easing: 'ease-out' });
      }
    }
    prev.current = next;
  }, [deps]);
  return ref;
}
