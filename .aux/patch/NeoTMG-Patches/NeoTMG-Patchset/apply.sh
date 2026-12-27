#!/bin/sh
# Apply from any directory inside the intended Libstone working tree.
set -eu
bundle=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(git rev-parse --show-toplevel)
cd "$root"
base=$(cat "$bundle/BASE.txt")
actual=$(git rev-parse HEAD)
if [ "$actual" != "$base" ]; then
    printf 'Warning: HEAD is %s; patch base is %s. Checking compatibility.\n' "$actual" "$base" >&2
fi
set -- "$bundle"/patches/*.patch
git apply --check "$@"
git apply "$@"
printf 'Applied all NeoTMG patches in %s\n' "$root"
