#!/usr/bin/env bash
# Build and run the host (macOS/Linux) unit tests.
set -euo pipefail

cd "$(dirname "$0")/.."
OUT=build/tests
mkdir -p "$OUT"
CFLAGS=(-std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -Isrc -Itests/include)

cc "${CFLAGS[@]}" -o "$OUT/test_remote" \
    tests/test_remote.c src/storage/remote.c src/ir/protocol.c
cc "${CFLAGS[@]}" -o "$OUT/test_encoders" \
    tests/test_encoders.c src/ir/encode.c src/ir/encoders/*.c src/ir/modulator.c \
    src/storage/remote.c src/ir/protocol.c
cc "${CFLAGS[@]}" -o "$OUT/test_capture" \
    tests/test_capture.c src/ir/capture.c src/ir/decode.c src/ir/protocol.c src/ir/encoders/*.c
cc "${CFLAGS[@]}" -o "$OUT/test_learned" \
    tests/test_learned.c src/storage/learned.c src/storage/remote.c src/ir/protocol.c \
    src/ir/encode.c src/ir/encoders/*.c
cc "${CFLAGS[@]}" -o "$OUT/test_layout" \
    tests/test_layout.c src/ui/layout.c src/storage/remote.c src/ir/protocol.c
cc "${CFLAGS[@]}" -o "$OUT/test_settings" tests/test_settings.c src/storage/settings.c

echo "== test_beamconv (python)"
python3 -I tests/test_beamconv.py 2>&1 | tail -1
echo "== test_capanalyze (python)"
python3 -I tests/test_capanalyze.py 2>&1 | tail -1

# Convert the import fixtures, then the C parser must accept every result.
IMPORT="$OUT/import"
rm -rf "$IMPORT" && mkdir -p "$IMPORT"
for f in tests/fixtures/import/*.lircd.conf; do
    python3 -I tools/beamconv.py lirc "$f" -o "$IMPORT" 2>/dev/null || true
done
python3 -I tools/beamconv.py irdb tests/fixtures/import/irdb.csv -o "$IMPORT/irdb.txt" 2>/dev/null

echo "== test_remote (+ remotes/ and converted files)"
"$OUT/test_remote" remotes/samsung_tv.txt remotes/*.txt "$IMPORT"/*.txt
echo "== test_encoders"
"$OUT/test_encoders"
echo "== test_capture"
"$OUT/test_capture"
echo "== test_learned"
"$OUT/test_learned" "$OUT/learned_test.txt"
echo "== test_layout"
"$OUT/test_layout"
echo "== test_settings"
"$OUT/test_settings" "$OUT/settings_test.txt"
