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

# Learn mode output: move captures to build/captures/<time>/, copy learned.txt
# (it stays on the card, it is the user's remote).
captures=("$DEST"/capture_*.bin)
if [ -e "${captures[0]}" ]; then
    CAP_DIR="build/captures/$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$CAP_DIR"
    mv "${captures[@]}" "$CAP_DIR/"
    echo "Moved ${#captures[@]} capture(s) to $CAP_DIR"
fi
if [ -f "$DEST/remotes/learned.txt" ]; then
    cp "$DEST/remotes/learned.txt" build/learned.txt
    echo "Copied learned.txt to build/learned.txt"
fi

cp -X build/EBOOT.PBP "$DEST/EBOOT.PBP"

# Remote files from the repo. Same-name files on the card are overwritten;
# other files on the card (the user's own remotes) are left alone.
mkdir -p "$DEST/remotes"
cp -X remotes/*.txt "$DEST/remotes/"
echo "Copied remotes: $(cd remotes && ls *.txt | tr '\n' ' ')"

# Test remotes with deliberate errors, only on request.
for f in tests/fixtures/*.txt; do
    name="$(basename "$f")"
    if [ "${DEPLOY_TEST_REMOTES:-0}" = "1" ]; then
        cp -X "$f" "$DEST/remotes/$name"
        echo "Copied test remote: $name"
    else
        rm -f "$DEST/remotes/$name"
    fi
done

# Remove macOS metadata files the PSP doesn't need.
find "$DEST" -name '._*' -delete 2>/dev/null || true
sync

echo "Deployed to $DEST/EBOOT.PBP"

# Eject so the card can be pulled out right away. Set NO_EJECT=1 to skip.
if [ "${NO_EJECT:-0}" != "1" ]; then
    diskutil eject "$PSP_VOLUME" >/dev/null && echo "Ejected $PSP_VOLUME"
fi
