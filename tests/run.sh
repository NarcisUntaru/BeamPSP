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

echo "== test_remote";   "$OUT/test_remote" remotes/samsung_tv.txt
echo "== test_encoders"; "$OUT/test_encoders"
