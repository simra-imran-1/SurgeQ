# Publishing the Arena

The Arena is a static site (`apps/web/dist`): HTML, JS, CSS and the `.wasm`. No server code. Check your course's rules on public links before publishing (docs/DECISIONS.md D8).

## Build the site (Windows)

1. Build WASM (docs/SETUP_WINDOWS.md step 5).
2. Command Prompt: `cd /d C:\dev\surgeq\apps\web`, then `npm ci`, `npm run build`, `npm run smoke`.
3. `dist\` is the whole site. `npm run preview` serves it at <http://localhost:4173/>.

Every push also builds it on Windows CI: on GitHub open **Actions → windows → latest run → Artifacts → surgeq-web-dist**.

## Netlify (manual deploy, no build on Netlify)

```bat
cd /d C:\dev\surgeq\apps\web
npx netlify-cli login
npx netlify-cli deploy --dir=dist            &:: draft URL: check it first
npx netlify-cli deploy --dir=dist --prod     &:: publish
```

Or drag the `dist` folder onto <https://app.netlify.com/drop>. `public/_headers` (copied into `dist`) serves `.wasm` as `application/wasm` and caches hashed assets.

After deploying, open the site, open **Simulator**, press the jump-to-end button (⏭), and check FIFO shows **48.0%** and SurgeQ **96.1%** on the default dispatch scenario (seed 42). Those are the native golden values.

## Automatic deploys from GitHub (recommended)

The Windows workflow can publish every tested push to `main`, so the live site always matches the code:

1. Netlify → **User settings → Applications → Personal access tokens → New access token**. Copy it.
2. Netlify → your site (surgeq-simulator) → **Site configuration → General → Site details**: copy the **Site ID**.
3. GitHub → the SurgeQ repo → **Settings → Secrets and variables → Actions → New repository secret**: add `NETLIFY_AUTH_TOKEN` (the token) and `NETLIFY_SITE_ID` (the Site ID).

From then on, the last step of the `wasm` job deploys `dist` after the build and browser smoke test pass. Without the secrets the step just prints that it skipped.

## Offline backup for recording

Keep a copy of `dist` and run `npm run preview` (or `python -m http.server` inside `dist`). Nothing on the page needs the internet: no fonts, analytics or CDNs.
