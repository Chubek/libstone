#!/bin/sh
set -eu
root=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
cp "$root/examples/demo.tex" .
"$root/plain" demo.tex >run.log
test -s plain.fmt
test ! -e plain.ps
test ! -e demo.dvi
grep -q '^%!PS-Adobe' demo.ps
test "$(grep -c '^%%Page:' demo.ps)" = 2
gs -q -dBATCH -dNOPAUSE -sDEVICE=nullpage demo.ps
cp demo.ps original.ps
# Hide the driver and ensure failure preserves the previous document.
mkdir empty
if PATH="$work/empty" "$root/tex82ps" -interaction=nonstopmode '&plain' demo.tex >failure.log 2>&1; then
    exit 1
fi
grep -q 'dvips failed' failure.log
cmp original.ps demo.ps
test -z "$(find . -name 'demo.ps.*' -print)"
echo "PostScript and conversion failure tests passed."
