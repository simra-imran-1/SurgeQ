# Windows setup (first time)

This gets you from a fresh Windows 10/11 machine to:

1. the **native** build (g++), with all tests passing, and
2. the **WebAssembly** build (Emscripten), with the *same* hello hash.

No WSL, no Docker. Expect about 45 minutes, most of it downloads.

You will use **two different terminals**. This is the most common source of confusion, so keep it straight:

| Build | Terminal | Compiler |
|---|---|---|
| Native | **MSYS2 UCRT64** | g++ from MSYS2 |
| WASM | **Command Prompt** (`cmd.exe`) | emcc from emsdk |

Never reuse one `build/...` folder for both. The presets keep them apart for you (`build/native-debug`, `build/native-release`, `build/wasm-release`).

---

## 1. Basic tools (once)

Open **PowerShell** and run:

```powershell
winget install --id Git.Git -e
winget install --id Kitware.CMake -e
winget install --id Ninja-build.Ninja -e
winget install --id Python.Python.3.12 -e
winget install --id Microsoft.VisualStudioCode -e
winget install --id OpenJS.NodeJS.LTS -e
```

Close and reopen any terminal afterwards so `PATH` is updated. Check in a new Command Prompt:

```bat
git --version
cmake --version
ninja --version
python --version
```

`cmake` must be **3.21 or newer** (presets need it).

> Node.js LTS (20.19 or newer) runs the web Arena (step 7). Python is only used to serve the small hello page in step 6.

## 2. MSYS2 and g++ (native compiler)

1. Install MSYS2 from <https://www.msys2.org/> into the default `C:\msys64`.
2. From the Start menu open **MSYS2 UCRT64** (not "MSYS2 MSYS", not "MINGW64").
3. Update, then install the compiler, CMake and Ninja *inside* MSYS2:

```bash
pacman -Syu
# if it says the terminal must close, close it, reopen MSYS2 UCRT64, run pacman -Syu again
pacman -S --needed git mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
g++ --version      # should mention "Built by MSYS2 project"
cmake --version
```

Inside MSYS2 your drives are under `/c/`, `/d/`, etc. So `C:\dev\surgeq` is `/c/dev/surgeq`.

## 3. Get the code and build natively

Pick a short path **without spaces**, e.g. `C:\dev\surgeq`. Copy the SurgeQ folder there (or `git clone` it once the GitHub repo has it). Then in **MSYS2 UCRT64**:

```bash
cd /c/dev/surgeq
cmake --preset native-debug          # configure: generates build/native-debug
cmake --build --preset native-debug  # compile
ctest --preset native-debug          # run all tests
```

You should end with `100% tests passed, 0 tests failed out of 5`. Then try the CLI:

```bash
./build/native-debug/surgeq_cli version
./build/native-debug/surgeq_cli hello --seed 42 --n 50000
# surgeq hello seed=42 n=50000 hash=257cfb80ffe03b99
```

Shortcut: `./scripts/build_native.sh debug` (or `release`) does all three steps.

**What the three commands mean.** `cmake --preset` *configures*: it reads `CMakeLists.txt` and writes Ninja build files into `build/native-debug`. You only need to re-run it when CMake files change (it re-runs itself when needed anyway). `cmake --build` *compiles* whatever changed. `ctest` *runs* the registered tests.

## 4. Emscripten SDK (WASM compiler)

Open a normal **Command Prompt** (`cmd.exe`, not PowerShell, not MSYS2):

```bat
mkdir C:\dev
git clone https://github.com/emscripten-core/emsdk.git C:\dev\emsdk
cd /d C:\dev\emsdk
emsdk install 7.0.5
emsdk activate 7.0.5
emsdk_env.bat
emcc --version
```

`emcc --version` should print `7.0.5`. We pin this exact version: every developer and every future CI run must use the same one, because the parity hashes are only guaranteed against a known toolchain. Don't use `latest`.

`emsdk_env.bat` only affects the **current** Command Prompt window. Run it again (`C:\dev\emsdk\emsdk_env.bat`) in every new window where you build WASM.

## 5. Build WASM and compare the hash

In the same Command Prompt (after `emsdk_env.bat`):

```bat
cd /d C:\dev\surgeq
cmake --preset wasm-release
cmake --build --preset wasm-release
ctest --preset wasm-release
```

All 6 tests should pass. The tests are the *same* C++ tests as the native build, compiled to WASM and run in Node. `hello_parity` and `hello_parity_js` check that the WASM hash equals the committed golden value in `tests/fixtures/hello_golden.txt`, which is exactly the native result. **That is the P0 gate: same number from g++ and from WASM.**

Shortcut: `scripts\build_wasm.bat` does steps 4's env setup plus all of step 5.

Check by hand:

```bat
node build\wasm-release\web\run_hello.mjs 42 50000
rem surgeq hello (wasm via node) abi=1 seed=42 n=50000 hash=257cfb80ffe03b99
```

## 6. See it in the browser

Browsers refuse to load `.wasm` from `file://`, so serve the folder over local HTTP:

```bat
cd /d C:\dev\surgeq\build\wasm-release\web
python -m http.server 8000
```

Open <http://localhost:8000/>, enter `257cfb80ffe03b99` as *expected*, click **Run**. It should say **MATCH**. Stop the server with Ctrl+C.

## 7. Run the Policy Arena (web app)

The Arena is a React app in `apps/web` that loads the WASM engine from step 5. In a normal **Command Prompt**:

```bat
cd /d C:\dev\surgeq\apps\web
npm ci
npm run dev
```

Open the address it prints (usually <http://localhost:5173/>). `npm run dev` first copies `build\wasm-release\web\surgeq.{mjs,wasm}` into `apps\web\public\wasm`, so **rebuild WASM (step 5) whenever you change C++**, then refresh the page.

Other commands:

| Command | What it does |
|---|---|
| `npm run build` | Type-checks and writes the static site to `apps\web\dist` |
| `npm run preview` | Serves `dist` locally, like the hosted site |
| `npm run smoke` | Opens `dist` in Chrome or Edge, runs the dispatch preset to the end and checks the numbers equal the native golden values |

## 8. Native CLI: compare policies without a browser

In **MSYS2 UCRT64** (after step 3):

```bash
./build/native-release/surgeq_cli run --preset dispatch            # all 5 policies, table
./build/native-release/surgeq_cli run --preset checkout --classes  # per-class breakdown
./build/native-release/surgeq_cli run --preset alerts --csv        # machine-readable
./build/native-release/surgeq_cli run --preset dispatch --load 2000 --seed 7 --selection-only
./build/native-release/surgeq_cli stress --arrivals 1000000        # 1M-arrival native stress
```

## 9. VS Code (optional but recommended)

1. Install the extensions **C/C++** (Microsoft) and **CMake Tools** (Microsoft).
2. Open the `C:\dev\surgeq` folder. `.vscode/settings.json` already tells CMake Tools to use the presets.
3. To make the integrated terminal MSYS2 UCRT64, add to your *user* settings:

```json
"terminal.integrated.profiles.windows": {
  "MSYS2 UCRT64": {
    "path": "C:\\msys64\\usr\\bin\\bash.exe",
    "args": ["--login", "-i"],
    "env": { "MSYSTEM": "UCRT64", "CHERE_INVOKING": "1" }
  }
}
```

4. For the native preset, CMake Tools must use the MSYS2 compiler. If it picks another one, set `"cmake.environment": { "PATH": "C:\\msys64\\ucrt64\\bin;${env:PATH}" }` in the workspace settings.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `g++: command not found` in MSYS2 | You opened "MSYS2 MSYS". Open **MSYS2 UCRT64**. |
| `Could not find toolchain file: /upstream/emscripten/...` | `EMSDK` isn't set: run `C:\dev\emsdk\emsdk_env.bat` in this window. |
| `CMake Error: ... does not match the generator used previously` | You mixed terminals in one build folder. Delete that `build\...` folder and configure again. |
| `ninja: command not found` / `CMAKE_MAKE_PROGRAM is not set` in cmd | Ninja isn't on the Windows PATH: `winget install Ninja-build.Ninja`, reopen cmd. |
| `hello_parity` fails with MISMATCH | Real problem: native and WASM disagree, or the hello workload changed. Don't just update the golden file. See docs/DECISIONS.md, "Changing a golden value". |
| Page stuck on "loading module..." | You opened the file directly. Use the `python -m http.server` step. |
| Arena says "Could not load the WebAssembly engine" | `apps\web\public\wasm` is missing or old: rebuild WASM (step 5), then `npm run dev` again. |
| Arena says "engine ABI x does not match UI ABI y" | The `.wasm` is from an older commit. Rebuild WASM (step 5). |
| `npm ci` fails with an engine error | Node is too old: `winget upgrade OpenJS.NodeJS.LTS`. |
| Paths with spaces break things | Keep everything under `C:\dev\`. |

## Sanitizers

MSYS2 g++ on Windows does not ship AddressSanitizer/UBSan. They were run on Linux for the week 1 code (all tests pass). On Windows, the optional alternative is the MSYS2 **CLANG64** environment (`mingw-w64-clang-x86_64-clang`, supports `-fsanitize=undefined`). Not required for week 1.
