#!/usr/bin/env bash
# Reproducible BLACKWIRE Phase 2 build and test verification script.
# Builds all 3 targets (host simulator, native FM-1 firmware, standalone browser emulator),
# runs deterministic C DSP unit & 60s soak tests (including waveguide guitar, 32-bar arranger,
# drum-muted musicality, reverb FREEZE, oscilloscope, and quality modes),
# host simulator integration tests, and static stack depth analysis.
#
# Usage:
#   scripts/verify_phase2.sh [--clean]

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

echo "=== [1/5] Building host simulator ==="
python3 fm1-base/tools/build.py . --host

echo "=== [2/5] Running deterministic C DSP unit & 60s soak tests ==="
gcc -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Werror -Wno-unused-function \
  -DPLAT_HOST -Ifm1-base/include -Idsp \
  tests/dsp_unit_test.c dsp/clock.c dsp/harmony.c dsp/drums.c dsp/bass.c dsp/guitar.c dsp/rhythm.c dsp/engine.c \
  -lm -o build/host/dsp_unit_test
build/host/dsp_unit_test

echo "=== [3/5] Running host simulator integration tests ==="
for test_file in tests/bw_presets.txt tests/bw_controls.txt tests/bw_midi.txt; do
  echo "--- $test_file ---"
  build/host/blackwire_host "$test_file" build/host
done

echo "=== [4/5] Building native FM-1 firmware (.fwsc, packed SRAM) ==="
python3 fm1-base/tools/build.py .
echo "--- Static stack depth (stack_depth.py) ---"
python3 fm1-base/tools/stack_depth.py build/blackwire.dis build/blackwire.elf --fn pad_voices_render

echo "=== [5/5] Building standalone WebAssembly browser emulator ==="
scripts/build_emulator.sh

echo "=== BLACKWIRE Phase 2 verification complete ==="
cat build/sizes.json
echo ""
ls -lh build/blackwire.fwsc build/blackwire.bin build/host/blackwire_host build/emulator/emu/app.wasm
