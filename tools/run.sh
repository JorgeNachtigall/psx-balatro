#!/usr/bin/env bash
# Starts the game in PCSX-Redux with its disc in the drive (docs/sound.md).   tools/run.sh [--headless]
# Each play's log stays in build/logs/ (the last 20); tools/perf.py sums up the newest one.
# GAME=dir plays dir/psx-port.ps-exe + dir/psx-port.bin instead (make play: build/play, the last checked pair).
# The options and the working folder are ~/projects/psxdev/tools/run.sh's, so the memory cards are the same ones.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
REDUX="${PCSX_REDUX:-$HOME/psxdev-tools/PCSX-Redux.app/Contents/MacOS/PCSX-Redux}"
BASE="$HOME/projects/psxdev"
SETTINGS="${REDUX_DIR:-$BASE/.pcsx-redux}"
EXE="${GAME:+$GAME/psx-port.ps-exe}"; EXE="${EXE:-$ROOT/psx/psx-port.ps-exe}"
BIN="${GAME:+$GAME/psx-port.bin}"; BIN="${BIN:-$ROOT/build/psx-port.bin}"
mkdir -p "$SETTINGS"
cd "$SETTINGS"
ARGS=(-portable -noupdate -interpreter -stdout -pcdrv -pcdrvbase "$BASE" -loadexe "$EXE" -run)
[ -f "$BIN" ] && ARGS+=(-iso "$BIN")
[ "${1:-}" != "--headless" ] || ARGS+=(-cli)
# Its stdout can't be a pipe (it segfaults): a log file, followed. perf.py stamps it into build/logs/ and shows it here.
: > run.log
"$REDUX" "${ARGS[@]}" -logfile "$SETTINGS/run.log" >/dev/null 2>&1 &
trap 'kill $(jobs -p) 2>/dev/null || true' EXIT INT TERM
tail -f -n +1 run.log > >(exec python3 "$ROOT/tools/perf.py" --keep "$ROOT/build/logs") &
wait %1 || true
sleep 1  # the last lines
