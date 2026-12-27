#!/bin/sh
set -eu
bundle=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(git rev-parse --show-toplevel)
cd "$root"
base=$(cat "$bundle/BASE.txt")
actual=$(git rev-parse HEAD)
if [ "$actual" != "$base" ]; then
    printf 'Warning: HEAD is %s; patch base is %s. Checking compatibility.\n' "$actual" "$base" >&2
fi
git apply --check "$bundle/combined.diff"
git apply "$bundle/combined.diff"
printf 'Applied all Shiba30 maturity and API patches in %s\n' "$root"
