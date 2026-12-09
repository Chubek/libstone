#!/bin/sh
set -eu
tilly=$1
root=$2
fixture=$root/examples/TextAndPaths.tly
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

"$tilly" check "$fixture" >"$tmp/out"
printf 'OK\n' >"$tmp/expected"
cmp "$tmp/out" "$tmp/expected"
"$tilly" run "$fixture" label 'guides/intro.md' >"$tmp/out"
cat >"$tmp/expected" <<'OUT'
CAFé
hello, world!
5
true
true
false
true
../drafts/intro.md
book/index.md
/tmp/index.md
chapters
/book
.gz
false
INTRO.MD
OUT
cmp "$tmp/out" "$tmp/expected"

program() {
    head -n 8 "$fixture" >"$tmp/program.tly"
    printf '%s\n' "$@" >>"$tmp/program.tly"
}

reject() {
    mode=$1
    diagnostic=$2
    if "$tilly" "$mode" "$tmp/program.tly" >"$tmp/out" 2>"$tmp/error"; then
        echo "unexpected success: $mode, wanted $diagnostic" >&2
        exit 1
    fi
    grep -F "$diagnostic" "$tmp/error" >/dev/null || { cat "$tmp/error" >&2; exit 1; }
}

program 'Path:Normalize{/../../};' 'Path:Normalize{a/../..};' \
        'Path:Normalize{};' 'Path:Dirname{a/};' 'Path:Basename{///};' \
        'Text:StartsWith(needle: ""){abc};' 'Text:EndsWith(needle: ""){abc};' \
        'Text:ByteLength { Path:Extension{.profile}; };' \
        'Text:ByteLength { Path:Extension{data.}; };'
"$tilly" run "$tmp/program.tly" >"$tmp/out"
printf '/\n..\n.\n.\n/\ntrue\ntrue\n0\n0\n' >"$tmp/expected"
cmp "$tmp/out" "$tmp/expected"

program 'Text:Contains{abc};'
reject check 'requires needle'
program 'Path:Join{file};'
reject check 'requires base'
program 'Text:Upper(from: name){literal};'
reject check 'takes one input'
program 'Text:Upper { Text:Lower{a}; Text:Lower{b}; };'
reject check 'takes one input'
program 'Path:Normalize { Text:ByteLength{x}; };'
"$tilly" check "$tmp/program.tly" >/dev/null
reject run 'requires a String input'
program 'Text:Upper(from: missing);'
reject run 'requires a String input'
