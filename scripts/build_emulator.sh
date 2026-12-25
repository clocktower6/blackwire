#!/usr/bin/env bash
# Build and assemble a self-contained, statically deployable browser emulator bundle
# using fm1-base's WebAssembly pipeline (shared C engine + virtual FM-1 panel + Web MIDI).
#
# Usage:
#   scripts/build_emulator.sh [OUTPUT_DIR]
#
# Defaults:
#   OUTPUT_DIR = build/emulator
#   X0X_FONTSET = terminus
#   FM1B_EMU = "resample midi"

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${1:-$REPO_ROOT/build/emulator}"

cd "$REPO_ROOT"

if [ ! -f "fm1-base/tools/build.py" ]; then
  echo "error: fm1-base submodule is not initialized. Run: git submodule update --init --recursive" >&2
  exit 1
fi

if ! command -v emcc >/dev/null 2>&1; then
  if [ -f "$HOME/.emsdk/emsdk_env.sh" ]; then
    EMSDK_QUIET=1 source "$HOME/.emsdk/emsdk_env.sh"
  else
    echo "error: emcc (Emscripten) not found on PATH and \$HOME/.emsdk not installed." >&2
    exit 1
  fi
fi

export X0X_FONTSET="${X0X_FONTSET:-terminus}"
export FM1B_EMU="${FM1B_EMU:-resample midi}"

echo "Building WebAssembly emulator (X0X_FONTSET=$X0X_FONTSET, FM1B_EMU='$FM1B_EMU')..."
python3 fm1-base/tools/build.py . --web

echo "Assembling self-contained static bundle in $OUT_DIR..."
rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/emu" "$OUT_DIR/fonts" "$OUT_DIR/words"

# Copy runtime emulator files, excluding leftover Emscripten intermediate objects (o2/) and empty web/.
cp -r build/emu/* "$OUT_DIR/emu/"
rm -rf "$OUT_DIR/emu/o2" "$OUT_DIR/emu/web"

# Copy local web fonts (referenced as ../fonts/fonts.css by emu/index.html).
cp -r fm1-base/web/fonts/* "$OUT_DIR/fonts/"

# Copy screen-reader words JSON (referenced as ../words/<hash>.json by emu/index.html,
# preventing any fallback fetch to an external host).
if [ -d "web/words" ]; then
  cp -r web/words/* "$OUT_DIR/words/"
fi

# Root landing redirect so serving or deploying OUT_DIR opens the emulator directly.
cat > "$OUT_DIR/index.html" <<'EOF'
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>BLACKWIRE — FM-1 Browser Emulator (OFFWORLD Baseline)</title>
  <meta http-equiv="refresh" content="0; url=emu/">
</head>
<body>
  <p><a href="emu/">Open FM-1 Browser Emulator</a></p>
</body>
</html>
EOF

# Verify required runtime assets exist.
required=(
  "$OUT_DIR/index.html"
  "$OUT_DIR/emu/index.html"
  "$OUT_DIR/emu/app.wasm"
  "$OUT_DIR/emu/worklet.js"
  "$OUT_DIR/emu/app.js"
  "$OUT_DIR/emu/app_worklet.js"
  "$OUT_DIR/emu/parts/resample_worklet.js"
  "$OUT_DIR/emu/parts/midi.js"
  "$OUT_DIR/emu/parts/midi_worklet.js"
  "$OUT_DIR/fonts/fonts.css"
)
for f in "${required[@]}"; do
  if [ ! -f "$f" ]; then
    echo "error: missing expected bundle file: $f" >&2
    exit 1
  fi
done

if ! ls "$OUT_DIR"/words/*.json >/dev/null 2>&1; then
  echo "error: missing words JSON in $OUT_DIR/words/" >&2
  exit 1
fi

# Verify no external script/stylesheet/font URLs are referenced in HTML/CSS.
if grep -rnE '(src|href|url)\s*=\s*["'\'']?https?://' "$OUT_DIR/index.html" "$OUT_DIR/emu/index.html" "$OUT_DIR/fonts/fonts.css" >/dev/null 2>&1; then
  echo "error: unexpected external URL found in HTML/CSS bundle" >&2
  exit 1
fi

BUNDLE_SIZE="$(du -sh "$OUT_DIR" | cut -f1)"
echo "Standalone browser emulator bundle ready: $OUT_DIR ($BUNDLE_SIZE)"
echo "Run locally: scripts/serve_emulator.sh"
