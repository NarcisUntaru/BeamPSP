#!/usr/bin/env bash
# Build the preview, install it in PPSSPP's memory stick and start it for
# interactive use. Every key press saves a screenshot (collect them with
# tools/shots.sh). Software rendering is required: with the GPU backends the
# app cannot read the screen back and the screenshots come out black.
set -euo pipefail

cd "$(dirname "$0")/.."
export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:$PATH"

PPSSPP="${PPSSPP:-/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL}"
MS="${PPSSPP_MEMSTICK:-$HOME/.config/ppsspp/PSP}"
GAME="$MS/GAME/BeamPSP"

psp-cmake -S . -B build-preview -DBEAMPSP_PREVIEW=ON >/dev/null
cmake --build build-preview -j >/dev/null

FONTS="$MS/NAND/flash0/font"
if [ ! -f "$FONTS/ltn0.pgf" ]; then
    mkdir -p "$FONTS"
    cp "$(dirname "$PPSSPP")/../Resources/assets/flash0/font/"* "$FONTS/"
fi

mkdir -p "$GAME/remotes"
rm -f "$GAME/preview_script"
cp build-preview/EBOOT.PBP "$GAME/"
cp remotes/*.txt tests/fixtures/*.txt "$GAME/remotes/"

nohup "$PPSSPP" --graphics=software "$GAME/EBOOT.PBP" >build-preview/play.log 2>&1 &
echo "PPSSPP started (pid $!)"
