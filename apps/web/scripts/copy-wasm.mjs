// Copies the Emscripten build output into public/wasm so Vite can serve it.
// Build it first (repo root, Command Prompt with emsdk_env.bat):
//   cmake --preset wasm-release && cmake --build --preset wasm-release
import { copyFileSync, existsSync, mkdirSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const src = resolve(here, '../../../build/wasm-release/web');
const dst = resolve(here, '../public/wasm');
const files = ['surgeq.mjs', 'surgeq.wasm'];

if (!files.every((f) => existsSync(join(src, f)))) {
  if (files.every((f) => existsSync(join(dst, f)))) {
    console.warn('[copy-wasm] no fresh WASM build found; using the existing public/wasm copy');
    process.exit(0);
  }
  console.error(`[copy-wasm] missing ${src}\\surgeq.{mjs,wasm}.\n` +
    'Build the WASM target first (see docs/SETUP_WINDOWS.md, step 5).');
  process.exit(1);
}
mkdirSync(dst, { recursive: true });
for (const f of files) copyFileSync(join(src, f), join(dst, f));
console.log(`[copy-wasm] copied ${files.join(', ')} -> public/wasm`);
