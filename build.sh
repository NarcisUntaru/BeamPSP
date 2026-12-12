#!/usr/bin/env bash
# Build BeamPSP -> build/EBOOT.PBP
set -euo pipefail

export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:$PATH"

cd "$(dirname "$0")"
psp-cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

echo
echo "Done: build/EBOOT.PBP"
echo "Copy it to the PSP at: ms0:/PSP/GAME/BeamPSP/EBOOT.PBP"
