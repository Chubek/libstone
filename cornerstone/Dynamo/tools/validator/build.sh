#!/bin/sh
# Build dynamo-validate, the Dynamo contract validator.
#
# Standalone build on third_party/valijson (header-only) + system jsoncpp.
# Dynamo is deliberately NOT part of the aggregate CMake build yet
# (cornerstone/Dynamo/AGENTS.md §8: no CMake target before a driver and a
# test suite exist), so this script compiles the validator directly.
#
# usage: tools/validator/build.sh [output-binary]
#
# The default output lives outside the repository under
# /mnt/warble/tempdir/opencode (the session scratch directory); override
# with the first argument or DYNAMO_VALIDATE_OUT.

set -eu

here=$(cd "$(dirname "$0")" && pwd)          # tools/validator
dynamo=$(cd "$here/../.." && pwd)            # cornerstone/Dynamo
repo=$(cd "$dynamo/../.." && pwd)            # libstone root

valijson="$repo/third_party/valijson"
if [ ! -d "$valijson/include/valijson" ]; then
    echo "error: valijson headers not found at $valijson" >&2
    exit 1
fi

# Pick a C++ compiler: $CXX, else c++, g++ or clang++, whichever exists.
cxx=${CXX:-}
if [ -z "$cxx" ]; then
    for candidate in c++ g++ clang++; do
        if command -v "$candidate" >/dev/null 2>&1; then
            cxx=$candidate
            break
        fi
    done
fi
if [ -z "$cxx" ]; then
    echo "error: no C++ compiler found (tried \$CXX, c++, g++, clang++)" >&2
    exit 1
fi

out=${1:-${DYNAMO_VALIDATE_OUT:-/mnt/warble/tempdir/opencode/dynamo-build/dynamo-validate}}
mkdir -p "$(dirname "$out")"

# -ljsoncpp is the only linked library; valijson is header-only.
"$cxx" -std=c++17 -O2 -Wall -Wextra \
    -I"$valijson/include" \
    -o "$out" \
    "$here/src/dynamo_validate.cpp" \
    -ljsoncpp

echo "built $out"
