#!/usr/bin/env bash
# Build BeamPSP and copy EBOOT.PBP to the PSP memory stick (USB mode).
set -euo pipefail

cd "$(dirname "$0")"
./build.sh

PSP_VOLUME="${PSP_VOLUME:-/Volumes/PSP}"
DEST="$PSP_VOLUME/PSP/GAME/BeamPSP"

if [ ! -d "$PSP_VOLUME/PSP/GAME" ]; then
    echo "Memory stick not mounted at $PSP_VOLUME (insert it in the card reader)." >&2
    exit 1
fi

mkdir -p "$DEST"

# Pull the log from the previous run before deploying the new build.
if [ -f "$DEST/log.txt" ]; then
    cp "$DEST/log.txt" build/last_log.txt
    echo "--- log from last run (build/last_log.txt) ---"
    cat build/last_log.txt
    echo "----------------------------------------------"
fi
cp build/EBOOT.PBP "$DEST/EBOOT.PBP"
# Remove macOS metadata files the PSP doesn't need.
find "$DEST" -name '._*' -delete 2>/dev/null || true
sync

echo "Deployed to $DEST/EBOOT.PBP"

# Eject so the card can be pulled out right away. Set NO_EJECT=1 to skip.
if [ "${NO_EJECT:-0}" != "1" ]; then
    diskutil eject "$PSP_VOLUME" >/dev/null && echo "Ejected $PSP_VOLUME"
fi
