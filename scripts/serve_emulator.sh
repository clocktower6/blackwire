#!/usr/bin/env bash
# Serve the standalone FM-1 browser emulator locally over HTTP on 127.0.0.1
# (treated as a Secure Context by browsers so AudioWorklet and Web MIDI work).
#
# Usage:
#   scripts/serve_emulator.sh [--rebuild] [PORT]
#
# Environment:
#   PORT = 8080 (default)
#   HOST = 127.0.0.1 (default)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="$REPO_ROOT/build/emulator"
REBUILD=0
PORT="${PORT:-8080}"
HOST="${HOST:-127.0.0.1}"

for arg in "$@"; do
  case "$arg" in
    --rebuild) REBUILD=1 ;;
    [0-9]*) PORT="$arg" ;;
    -h|--help)
      echo "Usage: $0 [--rebuild] [PORT]"
      exit 0
      ;;
    *)
      echo "Unknown argument: $arg" >&2
      exit 2
      ;;
  esac
done

if [ "$REBUILD" -eq 1 ] || [ ! -f "$OUT_DIR/emu/app.wasm" ]; then
  "$REPO_ROOT/scripts/build_emulator.sh" "$OUT_DIR"
fi

echo "Serving standalone FM-1 browser emulator from $OUT_DIR"
echo "Open in Chrome or Edge: http://localhost:${PORT}/emu/"
echo "Press Ctrl+C to stop."
exec python3 -m http.server "$PORT" --bind "$HOST" --directory "$OUT_DIR"
