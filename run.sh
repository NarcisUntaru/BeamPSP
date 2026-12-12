#!/usr/bin/env bash
# Build BeamPSP and run it on the PSP over USB through PSPLink.
# The PSP must be running PSPLink (PSP/GAME/PSPLink) and plugged in via USB.
set -euo pipefail

cd "$(dirname "$0")"
./build.sh

export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:$PATH"

# usbhostfs_pc serves build/ to the PSP as host0:/ and bridges pspsh.
if ! pgrep -x usbhostfs_pc >/dev/null; then
    nohup usbhostfs_pc "$PWD/build" > build/usbhostfs.log 2>&1 &
    echo "Started usbhostfs_pc (log: build/usbhostfs.log)"
    sleep 2
fi

# Kill any previous instance, then load and start the new build.
pspsh -e "reset" >/dev/null 2>&1 || true
sleep 2
pspsh -e "./BeamPSP.prx"
echo "Running on PSP."
