import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import type { Plugin } from 'vite';

// Preloads the Latin subsets of the two variable fonts used above the fold
// (Inter text, IBM Plex Mono numbers) so the hero never flashes in a fallback font.
function preloadFonts(): Plugin {
  return {
    name: 'surgeq-preload-fonts',
    enforce: 'post',
    transformIndexHtml(_html, ctx) {
      const files = Object.keys(ctx.bundle ?? {}).filter((f) => /(inter-latin-wght-normal|ibm-plex-mono-latin-(400|500)-normal)-[\w-]+\.woff2$/.test(f));
      return files.map((f) => ({ tag: 'link', attrs: { rel: 'preload', as: 'font', type: 'font/woff2', href: `./${f}`, crossorigin: '' }, injectTo: 'head' as const }));
    },
  };
}

// Relative base so the built site works from any folder or static host.
export default defineConfig({
  base: './',
  plugins: [react(), preloadFonts()],
  worker: { format: 'es' },
  server: { port: 5173 },
  build: { target: 'es2022', sourcemap: true },
});
