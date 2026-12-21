import type { ClassInfo, Frame } from '../engine/abi';
import { POLICIES } from '../engine/abi';
import { describe } from '../explain';

interface Props { frame: Frame | undefined; classes: ClassInfo[]; onInspect: (id: number) => void }

export function EventFeed({ frame, classes, onInspect }: Props) {
  const lines = frame ? [...frame.log].reverse().map((e) => describe(e, frame, classes)).filter((l) => l !== null) : [];
  return (
    <section aria-label={`Recent events: ${frame ? POLICIES[frame.policy] : ''}`}>
      <div className="log feed" aria-live="off">
        {lines.map((l, i) => (
          <button key={`${l.key}-${i}`} className={`log-line tone-${l.tone}`} onClick={() => onInspect(l.id)} title={`Inspect job #${l.id}`}>
            <span className="log-text">{l.text}</span><span className="log-t">{(l.time / 1000).toFixed(2)}s</span>
          </button>
        ))}
      </div>
    </section>
  );
}
