#!/usr/bin/env bash
# Build the UI preview, install it in PPSSPP's memory stick and run the
# scripted tour (screenshots as PNGs in build/preview/). The build stays
# installed: started from PPSSPP's game list it runs interactively and
# saves a screenshot after every key press (collect them with tools/shots.sh).
set -euo pipefail

cd "$(dirname "$0")/.."
export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:$PATH"

PPSSPP="${PPSSPP:-/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL}"
MS="${PPSSPP_MEMSTICK:-$HOME/.config/ppsspp/PSP}"
GAME="$MS/GAME/BeamPSP"
OUT=build/preview

psp-cmake -S . -B build-preview -DBEAMPSP_PREVIEW=ON >/dev/null
cmake --build build-preview -j >/dev/null

# PPSSPP looks for the firmware fonts in PSP/NAND/flash0.
FONTS="$MS/NAND/flash0/font"
if [ ! -f "$FONTS/ltn0.pgf" ]; then
    mkdir -p "$FONTS"
    cp "$(dirname "$PPSSPP")/../Resources/assets/flash0/font/"* "$FONTS/"
fi

mkdir -p "$GAME/remotes"
rm -f "$GAME"/preview_*.bmp "$GAME/log.txt" "$GAME/remotes/learned.txt" "$GAME/settings.txt"
cp build-preview/EBOOT.PBP "$GAME/"
cp remotes/*.txt tests/fixtures/*.txt "$GAME/remotes/"

# Scripted tour; software rendering so the app can read back the screen.
touch "$GAME/preview_script"
"$PPSSPP" --graphics=software "$GAME/EBOOT.PBP" >build-preview/ppsspp.log 2>&1 &
PID=$!
for _ in $(seq 1 90); do
    grep -q "preview done" "$GAME/log.txt" 2>/dev/null && break
    sleep 1
done
kill "$PID" 2>/dev/null || true
wait "$PID" 2>/dev/null || true
rm -f "$GAME/preview_script"

rm -rf "$OUT"
mkdir -p "$OUT"
for f in "$GAME"/preview_*.bmp; do
    [ -e "$f" ] || { echo "No screenshots (see $GAME/log.txt)" >&2; exit 1; }
    sips -s format png "$f" --out "$OUT/$(basename "${f%.bmp}" | sed 's/^preview_//').png" >/dev/null
done
rm -f "$GAME"/preview_*.bmp
cp "$GAME/log.txt" "$OUT/log.txt"
echo "Screenshots in $OUT:"
ls "$OUT"
