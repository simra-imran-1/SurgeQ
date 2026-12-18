// Calls the WASM module from Node and checks the hello hash.
//   node build/wasm-release/web/run_hello.mjs [seed] [n] [expectedHex]
// Exit code 0 = match (or no expectation given), 1 = mismatch.
import createSurgeQ from './surgeq.mjs';

const seed = BigInt(process.argv[2] ?? '42');
const n = Number(process.argv[3] ?? '50000');
const expect = process.argv[4];

const mod = await createSurgeQ();
const lo = Number(seed & 0xffffffffn);
const hi = Number((seed >> 32n) & 0xffffffffn);
const hex = mod.UTF8ToString(mod._sq_hello_hash_hex(lo, hi, n));
console.log(`surgeq hello (wasm via node) abi=${mod._sq_abi_version()} seed=${seed} n=${n} hash=${hex}`);
if (expect && expect !== hex) {
  console.error(`MISMATCH: expected ${expect}`);
  process.exit(1);
}
