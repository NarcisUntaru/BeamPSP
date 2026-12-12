#!/usr/bin/env bash
# Convert the screenshots the preview build took while it was used
# interactively in PPSSPP (one per key press) to PNGs in build/shots/.
set -euo pipefail

cd "$(dirname "$0")/.."
GAME="${PPSSPP_MEMSTICK:-$HOME/.config/ppsspp/PSP}/GAME/BeamPSP"
OUT=build/shots

rm -rf "$OUT"
mkdir -p "$OUT"
n=0
for f in "$GAME"/shot_*.bmp; do
    [ -e "$f" ] || break
    sips -s format png "$f" --out "$OUT/$(basename "${f%.bmp}").png" >/dev/null
    n=$((n + 1))
done
echo "$n screenshot(s) in $OUT"
