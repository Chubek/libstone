#!/bin/sh
# Build the dynamo-init C11 wrapper with a plain cc/c99 invocation.
# Dynamo is deliberately NOT part of the aggregate CMake build (AGENTS.md
# section 8: no CMake target until a driver and a test suite exist); this
# script is the standalone build entry.
set -e
cd "$(dirname "$0")"
CC=${CC:-cc}
CFLAGS=${CFLAGS:-"-std=c11 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L"}
# shellcheck disable=SC2086
$CC $CFLAGS -o dynamo-init dynamo-init.c
echo "built $(pwd)/dynamo-init"
