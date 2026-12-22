#!/bin/sh
set -eu

# Generate Python wrappers into the requested directory, without modifying
# the source tree. Compilation/linking is deliberately left to the caller.
if [ "$#" -ne 1 ]; then
    echo "Usage: sh $0 OUTPUT_DIRECTORY" >&2
    exit 2
fi

swig=${SWIG:-swig}
if ! command -v "$swig" >/dev/null 2>&1; then
    echo "SWIG executable not found: $swig. Set SWIG to its path or add it to PATH." >&2
    exit 127
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
mkdir -p -- "$1"
output_dir=$(CDPATH= cd -- "$1" && pwd)
exec "$swig" -python -I"$script_dir/../include" \
    -outdir "$output_dir" -o "$output_dir/Chomsky3_wrap.c" \
    "$script_dir/Chomsky3.i"
