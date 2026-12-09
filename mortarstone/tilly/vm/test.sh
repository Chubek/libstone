#!/bin/sh
set -eu
launcher=$1
guest=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
printf '20 22\n' > "$tmp/add"
printf 'stall\n' > "$tmp/stall"
printf 'overflow\n' > "$tmp/overflow"

DOMVIRT_OS=/must-not-be-opened "$launcher" run "$guest" --input "$tmp/add" 9</dev/null > "$tmp/out"
test "$(cat "$tmp/out")" = '42\x1b'
if "$launcher" run "$guest" > "$tmp/out" 2> "$tmp/err"; then exit 1; fi
grep -q 'native KVM initialization failed: test KVM unavailable' "$tmp/err"
test ! -s "$tmp/out"
rc=0
"$launcher" run "$guest" --input "$tmp/stall" --timeout-ms 100 > "$tmp/out" 2> "$tmp/err" || rc=$?
test "$rc" -eq 124
grep -q 'wall-clock timeout' "$tmp/err"
test ! -s "$tmp/out"
if "$launcher" run "$guest" --input "$tmp/overflow" > "$tmp/out" 2> "$tmp/err"; then exit 1; fi
grep -q 'serial output exceeds' "$tmp/err"
test ! -s "$tmp/out"
if "$launcher" run "$guest" --backend software > "$tmp/out" 2> "$tmp/err"; then exit 1; fi
grep -q 'unknown or duplicate option' "$tmp/err"
ln -s "$guest" "$tmp/link"
if "$launcher" run "$tmp/link" > "$tmp/out" 2> "$tmp/err"; then exit 1; fi
grep -q 'symlinks are not accepted' "$tmp/err"
mkfifo "$tmp/fifo"
if "$launcher" run "$guest" --input "$tmp/fifo" > "$tmp/out" 2> "$tmp/err"; then exit 1; fi
grep -q 'regular file' "$tmp/err"
