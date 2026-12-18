#!/usr/bin/env bash
# Builds and tests the native target. Run from the repo root in the
# MSYS2 UCRT64 terminal:   ./scripts/build_native.sh [debug|release]
set -euo pipefail
cfg="${1:-debug}"
cmake --preset "native-${cfg}" ${SURGEQ_WERROR:+-DSURGEQ_WERROR=$SURGEQ_WERROR}
cmake --build --preset "native-${cfg}"
ctest --preset "native-${cfg}"
