#!/usr/bin/env bash
# Headless smoke run of the real game binary: drives the menus, a Platform
# Mode level, Non-Stop Mode and the editor, and saves screenshots to
# build/smoke-*.png. Uses Xvfb when available (CI / servers), otherwise runs
# on the current display.
set -euo pipefail

cd "$(dirname "$0")/.."
BIN=build/tempo_drift
PREFIX=build/smoke

if [ ! -x "$BIN" ]; then
    echo "game not built; run: make" >&2
    exit 1
fi

if command -v Xvfb >/dev/null 2>&1; then
    DISPLAY_ID=:$((98 + RANDOM % 800))
    Xvfb "$DISPLAY_ID" -screen 0 1280x720x24 -nolisten tcp &
    XVFB_PID=$!
    trap 'kill $XVFB_PID 2>/dev/null || true' EXIT
    sleep 1.5
    if DISPLAY="$DISPLAY_ID" timeout 240 "$BIN" --smoke "$PREFIX"; then
        echo "smoke OK (screenshots: ${PREFIX}-*.png)"
        exit 0
    fi
    exit 1
fi

echo "-- no Xvfb found; running on the current display"
timeout 240 "$BIN" --smoke "$PREFIX"
