#!/usr/bin/env bash
# Reproducible Phase 0 baseline verification script.
# Builds the unmodified OFFWORLD baseline for all three targets (host simulator,
# native FM-1 firmware, standalone WebAssembly browser emulator) and runs all
# five host simulator test suites.
#
# Usage:
#   scripts/verify_baseline.sh [--clean]

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

if [ "${1:-}" = "--clean" ]; then
  rm -rf build
fi

if [ ! -f "fm1-base/tools/build.py" ]; then
  echo "error: fm1-base submodule not initialized. Run: git submodule update --init --recursive" >&2
  exit 1
fi

if ! command -v emcc >/dev/null 2>&1 && [ -f "$HOME/.emsdk/emsdk_env.sh" ]; then
  EMSDK_QUIET=1 source "$HOME/.emsdk/emsdk_env.sh"
fi

export X0X_FONTSET="${X0X_FONTSET:-terminus}"

echo "=== [1/4] Building host simulator ==="
python3 fm1-base/tools/build.py . --host

echo "=== [2/4] Running host simulator test suites ==="
for test_file in tests/basic.txt tests/split.txt tests/glide.txt tests/world.txt tests/midi.txt; do
  echo "--- $test_file ---"
  build/host/offworld_host "$test_file" build/host
done

echo "=== [3/4] Building native FM-1 firmware (.fwsc) ==="
python3 fm1-base/tools/build.py .

echo "=== [4/4] Building standalone WebAssembly browser emulator ==="
scripts/build_emulator.sh

echo "=== Baseline verification complete ==="
cat build/sizes.json
echo ""
ls -lh build/offworld.fwsc build/offworld.bin build/host/offworld_host build/emulator/emu/app.wasm
