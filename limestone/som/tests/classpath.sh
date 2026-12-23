#!/bin/sh
set -eu

som=${1:-./build/som}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' 0
mkdir "$tmp/first" "$tmp/second" "$tmp/entry"

cat >"$tmp/entry/Entry.som" <<'SOM'
Entry = Base ()
SOM
cat >"$tmp/first/Base.som" <<'SOM'
Base = (
  run = ( 'wrong entry point' println )
  run: args = (
    (args at: 1) class name asString println.
    (args at: 1) println.
    (args length > 1) ifTrue: [ (args at: 2) println ].
    Helper value println
  )
)
SOM
cat >"$tmp/first/Helper.som" <<'SOM'
Helper = ( ---- value = ( ^ 42 ) )
SOM
cat >"$tmp/second/Helper.som" <<'SOM'
Helper = ( ---- value = ( ^ 99 ) )
SOM

test "$("$som" -cp "$tmp/entry:$tmp/first:$tmp/second" Entry hello)" = "String
Entry
hello
42"
test "$("$som" -cp "$tmp/first:$tmp/second" "$tmp/entry/Entry.som")" = "String
Entry
42"
test "$("$som" -cp "$tmp/first" "$tmp/entry/Entry.som" -- -arg)" = "Symbol
#Entry
-arg
42"
test "$("$som" -cp "$tmp/second" "$tmp/first/Helper.som" -e 'Helper value')" = 42

printf '%s\n' 'CycleA = CycleB ()' >"$tmp/first/CycleA.som"
printf '%s\n' 'CycleB = CycleA ()' >"$tmp/first/CycleB.som"
if "$som" -cp "$tmp/first" CycleA >"$tmp/out" 2>"$tmp/error"; then
    exit 1
fi
grep -q 'cyclic class loading' "$tmp/error"

printf '%s\n' 'Wrong = ()' >"$tmp/first/Mismatch.som"
printf '%s\n' 'Mismatch = ()' >"$tmp/second/Mismatch.som"
if "$som" -cp "$tmp/first:$tmp/second" -e 'Mismatch' >"$tmp/out" 2>"$tmp/error"; then
    exit 1
fi
grep -q 'expected class Mismatch, found Wrong' "$tmp/error"

status=0
"$som" -e 'system exit: 17' >"$tmp/out" 2>"$tmp/error" || status=$?
test "$status" -eq 17
test ! -s "$tmp/error"

printf 'a\000b' >"$tmp/readable"
test "$("$som" -e "(system loadFile: '$tmp/readable') length")" = 3
test "$("$som" -e "system loadFile: '$tmp/missing'")" = nil
"$som" -e 'system printStackTrace' >"$tmp/out" 2>"$tmp/error"
grep -q 'System>>printStackTrace' "$tmp/error"
