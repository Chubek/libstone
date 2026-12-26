#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(git rev-parse --show-toplevel)
cd "$root"
base=48804db66e80ecd0348db6cbc50268113c03dad8
head=$(git rev-parse HEAD)
if [ "$head" != "$base" ]; then
    printf '%s\n' "Note: HEAD differs from the verified base $base; checking compatibility." >&2
fi
# No overlapping patch paths; collective preflight before writing.
set -- "${1:-}" "$here"/0*.patch
mode=$1
shift
case "$mode" in
    --check) git apply --check "$@" ;;
    "") git apply --check "$@"; git apply "$@" ;;
    *) printf '%s\n' "Usage: $0 [--check]" >&2; exit 2 ;;
esac
