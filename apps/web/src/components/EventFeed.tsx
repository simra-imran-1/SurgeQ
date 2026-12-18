import type { ClassInfo, Frame } from '../engine/abi';
import { LogKind, OUTCOMES, POLICIES } from '../engine/abi';

interface Props { frame: Frame | undefined; classes: ClassInfo[]; onInspect: (id: number) => void }

export function EventFeed({ frame, classes, onInspect }: Props) {
  const items = frame ? [...frame.log].reverse() : [];
  return (
    <section className="panel" aria-label="Recent events">
      <h2>Events <span className="h2-tag">{frame ? POLICIES[frame.policy] : ''}</span></h2>
      <div className="feed" aria-live="off">
        {items.length === 0 && <div className="muted">Press Play.</div>}
        {items.map((e, i) => {
          const t = <span className="t">{(e.time / 1000).toFixed(3)}</span>;
          if (e.kind === LogKind.Capacity) return <div key={i}>{t}capacity → {e.id} workers</div>;
          const name = classes[e.cls]?.name ?? '';
          let text = '';
          let cls = '';
          switch (e.kind) {
            case LogKind.Dispatch: text = `→ worker ${e.worker + 1}${e.attempt ? ` (retry ${e.attempt})` : ''}`; break;
            case LogKind.Retry: text = `failed, retry ${e.attempt} scheduled`; cls = 'o-bad'; break;
            case LogKind.Promote: text = 'promoted to urgent'; break;
            case LogKind.Pending: text = 'queue full: waiting in pending buffer'; break;
            case LogKind.Terminal: text = OUTCOMES[e.outcome]; cls = e.outcome === 1 ? 'o-good' : 'o-bad'; break;
          }
          return (
            <div key={i} onClick={() => onInspect(e.id)} title={`Inspect job #${e.id}`}>
              {t}#{e.id} <span className="muted">{name}</span> <span className={cls}>{text}</span>
            </div>
          );
        })}
      </div>
    </section>
  );
}
