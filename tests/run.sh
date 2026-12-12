#!/usr/bin/env bash
# Build and run the host (macOS/Linux) unit tests.
set -euo pipefail

cd "$(dirname "$0")/.."
OUT=build/tests
mkdir -p "$OUT"

cc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -Isrc \
    -o "$OUT/test_remote" tests/test_remote.c src/storage/remote.c src/ir/protocol.c
"$OUT/test_remote" remotes/samsung_tv.txt
