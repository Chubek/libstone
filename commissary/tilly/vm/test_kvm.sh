#!/bin/sh
set -eu
if ! test -r /dev/kvm || ! test -w /dev/kvm; then
  printf '%s\n' 'SKIP: /dev/kvm is not accessible; no guest was run' >&2
  exit 77
fi
launcher=$1
guest=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
printf '20 22\n' > "$tmp/add"
"$launcher" run "$guest" --input "$tmp/add" > "$tmp/output"
printf '42\n' > "$tmp/expected"
cmp "$tmp/expected" "$tmp/output"
