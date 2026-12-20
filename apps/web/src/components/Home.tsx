import { useEffect, useRef } from 'react';
import { Hero } from '../home/Hero';

const STEPS = [
  ['01', 'Traffic arrives', 'A seeded generator creates one stream of jobs: urgent calls, routine updates, paperwork. Every policy gets exactly the same arrivals.'],
  ['02', 'The queue overflows', 'A surge brings more work than the workers can handle. Something has to wait, and something has to go.'],
  ['03', 'Policies choose', 'FIFO serves in arrival order. SurgeQ serves urgent work first, then the best value per millisecond. Compare what each one saved.'],
];

const USES = [
  ['Emergency dispatch', 'Cardiac calls must not wait behind paperwork when a storm doubles the call volume.'],
  ['Checkout and payments', 'Payments are protected and never dropped, while browsing traffic gives way.'],
  ['Alert storms', 'Duplicate alerts are merged, so one outage does not bury every other signal.'],
  ['Learning data structures', 'Watch a real binary heap, hash map and ring buffer make every decision live.'],
];

const BUILT = ['C++17 engine', 'WebAssembly', 'Indexed binary heap', 'Hash map', 'Ring buffer', 'Slab allocator', 'React'];

const TEAM = ['Simra Imran', 'Muhammad Hamza Hashim', 'Muhammad Shehryar Azhar', 'Meriam Zahra'];

/** Adds .in to .reveal elements as they scroll into view. */
function useReveal() {
  const ref = useRef<HTMLDivElement>(null);
  useEffect(() => {
    const root = ref.current;
    if (!root) return;
    const els = Array.from(root.querySelectorAll('.reveal'));
    if (typeof IntersectionObserver !== 'function') { els.forEach((e) => e.classList.add('in')); return; }
    const io = new IntersectionObserver((entries) => {
      for (const e of entries) if (e.isIntersecting) { e.target.classList.add('in'); io.unobserve(e.target); }
    }, { threshold: 0.2 });
    els.forEach((e) => io.observe(e));
    return () => io.disconnect();
  }, []);
  return ref;
}

export function Home() {
  const ref = useReveal();
  return (
    <div className="home" ref={ref}>
      <section className="hero">
        <div className="hero-text">
          <p className="eyebrow">Overload scheduling simulator</p>
          <h1>When traffic surges, decide what survives.</h1>
          <p className="lede">
            Every system has moments with more work than workers. SurgeQ replays the same surge under different
            scheduling policies, so you can see which jobs each one saves and which it loses.
          </p>
          <div className="cta">
            <a className="btn primary lg" href="#/arena">Open the simulator</a>
            <a className="btn lg ghost" href="#/how">How it works</a>
          </div>
        </div>
        <Hero />
      </section>

      <section className="built" aria-label="Built with">
        {BUILT.map((b) => <span key={b}>{b}</span>)}
        <a href="https://github.com/simra-imran-1/SurgeQ" target="_blank" rel="noreferrer">Source on GitHub ↗</a>
      </section>

      <section className="band-section">
        <h2 className="reveal">What it does</h2>
        <div className="steps">
          {STEPS.map(([n, t, d], i) => (
            <div key={n} className="step reveal" style={{ transitionDelay: `${i * 90}ms` }}>
              <span className="step-n">{n}</span><h3>{t}</h3><p>{d}</p>
            </div>
          ))}
        </div>
      </section>

      <section className="band-section">
        <h2 className="reveal">Where it helps</h2>
        <div className="uses">
          {USES.map(([t, d], i) => (
            <div key={t} className="use reveal" style={{ transitionDelay: `${i * 70}ms` }}><h3>{t}</h3><p>{d}</p></div>
          ))}
        </div>
      </section>

      <section className="closing reveal">
        <p>A C++ scheduling engine, compiled to WebAssembly and running in your browser. All scenarios use synthetic data.</p>
        <a className="btn primary lg" href="#/arena">Start a simulation</a>
      </section>

      <footer className="site-footer">
        <span>A Data Structures and Algorithms course project by {TEAM.slice(0, -1).join(', ')} and {TEAM[TEAM.length - 1]}.</span>
      </footer>
    </div>
  );
}
