#!/bin/sh
# Usage: sh tests/yantlr-extended-smoke.sh /absolute/path/to/ly1 /absolute/path/to/millstone
set -eu
ly1=$1
root=$2
lib=$root/library/yantlr
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"$ly1" inspect "$lib/flow.y1" | grep 'Services\[Flow\]::Run'
"$ly1" services | grep 'Services\[Flow\]::Analyze'
"$ly1" check - "$lib/flow.y1"
"$ly1" extract - "$lib/flow.y1" flow.json | grep '"value":120'
"$ly1" build - "$lib/flow.y1" "$work/out"
test -s "$work/out/factorial.c"
if "$ly1" build - "$lib/flow.y1" "$work/out"; then exit 1; fi
"$ly1" build "$lib/extended-services.lua" "$lib/extended-services.y1" "$work/lua"
test -s "$work/lua/lua-generated.c"
grep '"folded":1' "$work/lua/lua.json"
# Check that a core failure hides staged output and never creates the directory.
cat > "$work/fail.y1" <<'Y1'
intermediary "Failure";
set A Services[IO]::Emit "partial.txt" "data";
set B Services[Diag]::Fail!"intentional failure";
Y1
if "$ly1" build - "$work/fail.y1" "$work/failout"; then exit 1; fi
test ! -e "$work/failout"
# Prefix collision triggers publication failure and cleanup.
cat > "$work/collision.y1" <<'Y1'
intermediary "Collision";
set A Services[IO]::Emit "a" "data";
set B Services[IO]::Emit "a/b" "data";
Y1
if "$ly1" build - "$work/collision.y1" "$work/collision"; then exit 1; fi
test ! -e "$work/collision"
