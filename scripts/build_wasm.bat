@echo off
rem Builds and tests the WebAssembly target from a normal Windows Command Prompt.
rem Usage (from the repo root):   scripts\build_wasm.bat
rem Assumes emsdk is at C:\dev\emsdk (change EMSDK_DIR below if not).
setlocal
set EMSDK_DIR=C:\dev\emsdk
if not exist "%EMSDK_DIR%\emsdk_env.bat" (
  echo emsdk not found at %EMSDK_DIR%. See docs\SETUP_WINDOWS.md step 4.
  exit /b 1
)
call "%EMSDK_DIR%\emsdk_env.bat" >nul
set EXTRA=
if defined SURGEQ_WERROR set EXTRA=-DSURGEQ_WERROR=%SURGEQ_WERROR%
cmake --preset wasm-release %EXTRA% || exit /b 1
cmake --build --preset wasm-release || exit /b 1
ctest --preset wasm-release || exit /b 1
echo.
echo WASM build OK. To view the browser page:
echo   cd build\wasm-release\web
echo   python -m http.server 8000
echo then open http://localhost:8000/
