import { useEffect, useState } from 'react';
import { Arena } from './components/Arena';
import { Home } from './components/Home';
import { HowItWorks } from './components/HowItWorks';
import { Logo } from './components/Logo';

type Route = 'home' | 'arena' | 'how';
const routeOf = (): Route => {
  const h = location.hash;
  if (h.startsWith('#/arena')) return 'arena';
  if (h.startsWith('#/how')) return 'how';
  return 'home';
};

export function App() {
  const [route, setRoute] = useState<Route>(routeOf);
  useEffect(() => {
    const on = () => { setRoute(routeOf()); window.scrollTo(0, 0); };
    window.addEventListener('hashchange', on);
    return () => window.removeEventListener('hashchange', on);
  }, []);
  const cur = (r: Route) => (route === r ? 'page' : undefined);
  return (
    <>
      <header className="topbar">
        <a className="brand" href="#/"><Logo size={22} /><span>SurgeQ</span></a>
        <nav className="nav" aria-label="Main">
          <a href="#/" aria-current={cur('home')}>Home</a>
          <a href="#/arena" aria-current={cur('arena')}>Simulator</a>
          <a href="#/how" aria-current={cur('how')}>How it works</a>
        </nav>
      </header>
      <main>
        {route === 'home' && <Home />}
        {/* The simulator stays mounted so the engine boots early and keeps its state across pages. */}
        <div hidden={route !== 'arena'}><Arena /></div>
        {route === 'how' && <HowItWorks />}
      </main>
    </>
  );
}
