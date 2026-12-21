import { Hero } from '../home/Hero';

const STEPS = [
  ['01', 'Same traffic', 'Every policy gets identical arrivals.'],
  ['02', 'A surge hits', 'More work than workers.'],
  ['03', 'Compare', 'See what each policy saved.'],
];

const USES = ['Emergency dispatch', 'Checkout and payments', 'Alert storms', 'Learning data structures'];

const TEAM = ['Simra Imran', 'Muhammad Hamza Hashim', 'Muhammad Shehryar Azhar', 'Meriam Zahra'];

export function Home() {
  return (
    <div className="home">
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
          {STEPS.map(([n, t, d]) => (
            <div key={n} className="step">
              <span className="step-n">{n}</span><h3>{t}</h3><p>{d}</p>
            </div>
          ))}
        </div>
      </section>

      <section className="band-section">
        <h2>Use cases</h2>
        <div className="uses">
          {USES.map((t) => (
            <div key={t} className="use"><h3>{t}</h3></div>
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
