import { Logo } from './Logo';

const STEPS = [
  ['01', 'Same traffic', 'A seeded generator creates one stream of jobs. Every policy gets exactly the same arrivals.'],
  ['02', 'Side by side', 'Each policy runs in its own lane: who gets served, who waits, who is dropped.'],
  ['03', 'What survived', 'Compare the value delivered on time, the deadlines hit and the latency.'],
];

const USES = [
  ['Emergency dispatch', 'Cardiac calls must not wait behind paperwork when a storm doubles the call volume.'],
  ['Checkout and payments', 'Payments are protected and never dropped, while browsing traffic gives way.'],
  ['Alert storms', 'Duplicate alerts are merged, so one outage does not bury every other signal.'],
  ['Learning data structures', 'Watch a real binary heap, hash map and ring buffer make every decision live.'],
];

export function Home() {
  return (
    <div className="home">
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
        <div className="hero-card" aria-label="Example result">
          <div className="hero-mark"><Logo size={44} /></div>
          <p className="cap">Same 60 s of dispatch traffic, same 4 workers</p>
          <div className="duel">
            <div><span className="metric dim">48%</span><span className="who">FIFO</span></div>
            <div><span className="metric hotc">96%</span><span className="who">SurgeQ</span></div>
          </div>
          <p className="cap">of the value delivered on time</p>
        </div>
      </section>

      <section className="band-section">
        <h2>What it does</h2>
        <div className="steps">
          {STEPS.map(([n, t, d]) => (
            <div key={n} className="step"><span className="metric small">{n}</span><h3>{t}</h3><p>{d}</p></div>
          ))}
        </div>
      </section>

      <section className="band-section">
        <h2>Where it helps</h2>
        <div className="uses">
          {USES.map(([t, d]) => (
            <div key={t} className="use"><h3>{t}</h3><p>{d}</p></div>
          ))}
        </div>
      </section>

      <section className="closing">
        <p>A C++ scheduling engine, compiled to WebAssembly and running in your browser. All scenarios use synthetic data.</p>
        <a className="btn primary lg" href="#/arena">Start a simulation</a>
      </section>
    </div>
  );
}
