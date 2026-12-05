#!/bin/sh
# Build and run the standalone SDK unit tests.
#
# Usage: tests/sdk/run.sh <tilly-binary> <source-root>
set -eu
tilly=${1:-build/tilly}
root=${2:-.}
gen=${3:-build}
case "$gen" in /*) ;; *) gen="$root/$gen";; esac
cd "$root"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

CXX=${CXX:-c++}
CC=${CC:-cc}
INC="-Iinclude -Isrc/sdk -I$gen"
FLAGS="-std=c++20 -Wall -Wextra -Wno-unused-parameter"

cc -std=c11 $INC -c "$gen/TillyAST.c" -o "$tmp/TillyAST.o"
cc -std=c11 $INC -c "$gen/TillyParser.c" -o "$tmp/TillyParser.o"

build_and_run() {
    name=$1
    shift
    if [ ! -f "tests/sdk/$name.cpp" ] || [ ! -f "src/sdk/$name.cpp" ]; then
        echo "sdk/$name: skipped (missing test or implementation)" >&2
        return 0
    fi
    objects=""
    for source in "$@"; do
        case "$source" in
            build/*.c) object="$tmp/$(basename "$source" .c).o";;
            *.c) object="$tmp/$(basename "$source" .c).o"; cc -std=c11 $INC -c "$source" -o "$object";;
            *) object="$tmp/$(basename "$source" .cpp).o"; $CXX $FLAGS $INC -c "$source" -o "$object";;
        esac
        objects="$objects $object"
    done
    $CXX $FLAGS $INC "tests/sdk/$name.cpp" $objects -o "$tmp/$name"
    "$tmp/$name"
}

build_and_run value src/sdk/value.cpp
build_and_run diagnostics src/sdk/diagnostics.cpp src/sdk/value.cpp
build_and_run environ src/sdk/environ.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp
build_and_run directive src/sdk/directive.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp
build_and_run frontend src/sdk/frontend.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp "$gen/TillyAST.c" "$gen/TillyParser.c"
build_and_run loader src/sdk/loader.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp
build_and_run ffi src/sdk/ffi.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp
build_and_run intrin src/sdk/intrin.cpp src/sdk/ffi.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp
build_and_run kernel src/sdk/kernel.cpp src/sdk/intrin.cpp src/sdk/ffi.cpp src/sdk/value.cpp src/sdk/diagnostics.cpp
