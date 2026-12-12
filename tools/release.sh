#!/usr/bin/env bash
# Build a clean release and pack it as build/release/BeamPSP-<version>.zip,
# laid out for the root of the memory stick (PSP/GAME/BeamPSP/...).
set -euo pipefail

cd "$(dirname "$0")/.."
VERSION=$(sed -n 's/^#define BEAMPSP_VERSION *"\(.*\)"/\1/p' src/version.h)
OUT=build/release
STAGE="$OUT/stage"

tests/run.sh >/dev/null
./build.sh >/dev/null

rm -rf "$STAGE"
mkdir -p "$STAGE/PSP/GAME/BeamPSP/remotes"
cp build/EBOOT.PBP "$STAGE/PSP/GAME/BeamPSP/"
cp remotes/*.txt "$STAGE/PSP/GAME/BeamPSP/remotes/"
cp README.md LICENSE "$STAGE/"

ZIP="$OUT/BeamPSP-$VERSION.zip"
rm -f "$ZIP"
(cd "$STAGE" && zip -qr -X "../$(basename "$ZIP")" .)
rm -rf "$STAGE"
echo "$ZIP"
unzip -l "$ZIP"
