// Browser smoke test: serves dist/, opens it in Chrome or Edge, plays the
// dispatch preset to the end and checks the numbers match the native CLI's
// golden values (tests/fixtures/sim_golden_dispatch.csv).
//   npm run build && npm run smoke
import { chromium } from 'playwright-core';
import { existsSync, readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const dist = resolve(here, '../dist');
const golden = readFileSync(resolve(here, '../../../tests/fixtures/sim_golden_dispatch.csv'), 'utf8').trim().split(/\r?\n/);
const header = golden[0].split(',');
const rows = Object.fromEntries(golden.slice(1).map((l) => { const c = l.split(','); return [c[1], c]; }));
const ppm = (policy) => Number(rows[policy][header.indexOf('value_delivered_ppm')]);
const expect = (policy) => `${(ppm(policy) / 10000).toFixed(1)}%`;

const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm', '.svg': 'image/svg+xml', '.map': 'application/json' };
const server = createServer((req, res) => {
  const path = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  const file = join(dist, path === '/' ? 'index.html' : path);
  if (!file.startsWith(dist) || !existsSync(file)) { res.writeHead(404); res.end(); return; }
  res.writeHead(200, { 'content-type': types[extname(file)] ?? 'application/octet-stream' });
  res.end(readFileSync(file));
}).listen(0);
const url = `http://127.0.0.1:${server.address().port}/`;

const candidates = [process.env.CHROME_PATH,
  'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
  'C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe',
  '/usr/bin/google-chrome', '/usr/bin/chromium'].filter(Boolean);
const executablePath = candidates.find((p) => existsSync(p));
if (!executablePath) { console.error('No Chrome/Edge found; set CHROME_PATH'); process.exit(2); }

const browser = await chromium.launch({ executablePath, args: ['--no-sandbox'] });
let failed = false;
try {
  const page = await browser.newPage({ viewport: { width: 1440, height: 900 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('console', (m) => m.type() === 'error' && errors.push(m.text()));
  await page.goto(url + '#/arena');
  await page.waitForSelector('.lane .score .big', { timeout: 30000 });
  await page.click('[aria-label="Jump to end"]');
  await page.waitForFunction(() => document.querySelector('.timeline .num')?.textContent?.startsWith('01:00.0'), null, { timeout: 30000 });
  await page.waitForTimeout(300);
  const values = await page.$$eval('.lane .score .big', (els) => els.map((e) => e.getAttribute('data-value')));
  const want = [expect('FIFO'), expect('SurgeQ')];
  console.log(`browser: ${values.join(' / ')}   golden: ${want.join(' / ')}`);
  if (values[0] !== want[0] || values[1] !== want[1]) { console.error('MISMATCH with native golden'); failed = true; }
  // Scrub back (re-run from 0) and forward again: must land on the same numbers.
  await page.$eval('.track input[type=range]', (el) => { const s = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set; s.call(el, '5000'); el.dispatchEvent(new Event('input', { bubbles: true })); });
  await page.waitForTimeout(500);
  await page.click('[aria-label="Jump to end"]');
  await page.waitForTimeout(800);
  const again = await page.$$eval('.lane .score .big', (els) => els.map((e) => e.getAttribute('data-value')));
  if (again.join() !== values.join()) { console.error(`re-run differs: ${again.join(' / ')}`); failed = true; }
  if (errors.length) { console.error('page errors:\n' + errors.join('\n')); failed = true; }
} finally {
  await browser.close();
  server.close();
}
process.exit(failed ? 1 : 0);
