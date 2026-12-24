#!/bin/sh
set -eu
cd "$(dirname "$0")"
file=include/lapis.h
tmp="$file.tmp.$$"
trap 'rm -f "$tmp"' EXIT
{
 sed -n '1,/BEGIN SOM IR/p' "$file"
 cat ../../limestone/som/include/som_ir.h
 sed -n '/END SOM IR/,$p' "$file"
} > "$tmp"
if [ "${1-}" = --check ]; then cmp "$tmp" "$file"; else mv "$tmp" "$file"; fi
