import { useEffect, useRef } from 'react';
import { Hero } from '../home/Hero';

const STEPS = [
  ['01', 'Same traffic', 'Every policy gets identical arrivals.'],
  ['02', 'A surge hits', 'More work than workers.'],
  ['03', 'Compare', 'See what each policy saved.'],
];

const USES = ['Emergency dispatch', 'Checkout and payments', 'Alert storms', 'Learning data structures'];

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
          <h1>When traffic surges, decide what survives.</h1>
          <p className="lede">Replay one surge under different scheduling policies and see what each one saves.</p>
          <div className="cta">
            <a className="btn primary lg" href="#/arena">Open the simulator</a>
          </div>
        </div>
        <Hero />
      </section>

      <section className="band-section">
        <div className="steps">
          {STEPS.map(([n, t, d], i) => (
            <div key={n} className="step reveal" style={{ transitionDelay: `${i * 90}ms` }}>
              <span className="step-n">{n}</span><h3>{t}</h3><p>{d}</p>
            </div>
          ))}
        </div>
      </section>

      <section className="band-section">
        <h2 className="reveal">Use cases</h2>
        <div className="uses">
          {USES.map((t, i) => (
            <div key={t} className="use reveal" style={{ transitionDelay: `${i * 70}ms` }}><h3>{t}</h3></div>
          ))}
        </div>
      </section>

      <footer className="site-footer">
        <span>{TEAM.join(' · ')}</span>
        <a href="https://github.com/simra-imran-1/SurgeQ" target="_blank" rel="noreferrer">GitHub ↗</a>
      </footer>
    </div>
  );
}
