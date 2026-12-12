#!/usr/bin/env bash
# Build BeamPSP and copy EBOOT.PBP to the PSP memory stick (USB mode).
set -euo pipefail

cd "$(dirname "$0")"
./build.sh

PSP_VOLUME="${PSP_VOLUME:-/Volumes/PSP}"
DEST="$PSP_VOLUME/PSP/GAME/BeamPSP"

if [ ! -d "$PSP_VOLUME/PSP/GAME" ]; then
    echo "PSP not mounted at $PSP_VOLUME (enable USB mode on the PSP)." >&2
    exit 1
fi

mkdir -p "$DEST"
cp build/EBOOT.PBP "$DEST/EBOOT.PBP"
# Remove macOS metadata files the PSP doesn't need.
find "$DEST" -name '._*' -delete 2>/dev/null || true
sync

echo "Deployed to $DEST/EBOOT.PBP"
