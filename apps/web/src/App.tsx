import { useEffect, useState } from 'react';
import { Arena } from './components/Arena';
import { HowItWorks } from './components/HowItWorks';

type Route = 'arena' | 'how';
const routeOf = (): Route => (location.hash.startsWith('#/how') ? 'how' : 'arena');

function Logo() {
  return (
    <svg width="26" height="26" viewBox="0 0 32 32" aria-hidden="true">
      <g stroke="#FF4B1F" strokeWidth="3.2" strokeLinecap="round">
        <path d="M16 16 L16 5" /><path d="M16 16 L26 10.5" /><path d="M16 16 L26 21.5" /><path d="M16 16 L16 27" />
      </g>
      <circle cx="16" cy="16" r="2.8" fill="#fff" />
    </svg>
  );
}

export function App() {
  const [route, setRoute] = useState<Route>(routeOf);
  useEffect(() => {
    const on = () => setRoute(routeOf());
    window.addEventListener('hashchange', on);
    return () => window.removeEventListener('hashchange', on);
  }, []);
  return (
    <>
      <header className="topbar">
        <a className="brand" href="#/arena"><Logo /> SurgeQ <small>Policy Arena</small></a>
        <nav className="nav" aria-label="Main">
          <a href="#/arena" aria-current={route === 'arena' ? 'page' : undefined}>Arena</a>
          <a href="#/how" aria-current={route === 'how' ? 'page' : undefined}>How it works</a>
        </nav>
      </header>
      <main>
        {/* The arena stays mounted so the engine keeps its state across tabs. */}
        <div hidden={route !== 'arena'}><Arena /></div>
        {route === 'how' && <HowItWorks />}
      </main>
    </>
  );
}
