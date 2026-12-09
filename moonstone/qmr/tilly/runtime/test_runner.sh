#!/bin/sh
set -eu
runner=$1
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cat >"$tmp/main.lua" <<'LUA'
assert(type(2) == "number")
assert(tonumber("41") == 41)
assert(io == nil and os == nil and debug == nil and package == nil)
assert(load == nil and loadfile == nil and dofile == nil and require == nil)
local pieces = {}
for i, v in ipairs({40, 2}) do
    pieces[i] = tostring(v)
end
local keys = 0
for k, v in pairs({first = 1, second = 2}) do
    if type(k) == "string" then keys = keys + v end
end
assert(keys == 3)
local a, b = string.byte("ab", 1, 2)
return table.concat(pieces, "+") .. ":" .. string.sub("test", 2, -2) .. string.char(a, b, 0)
LUA
printf '40+2:esab\000' >"$tmp/expected"
"$runner" "$tmp/main.lua" >"$tmp/actual"
cmp "$tmp/expected" "$tmp/actual"

printf 'local x = 1\nreturn +\n' >"$tmp/bad.lua"
if "$runner" "$tmp/bad.lua" >"$tmp/actual" 2>"$tmp/error"; then
    echo 'invalid input unexpectedly parsed' >&2
    exit 1
fi
test ! -s "$tmp/actual"
grep -Eq '^qmr-mune: parse:2:[0-9]+:' "$tmp/error"

printf 'local x = 1\nerror("QMR custom failure")\n' >"$tmp/bad.lua"
if "$runner" "$tmp/bad.lua" >"$tmp/actual" 2>"$tmp/error"; then
    echo 'error unexpectedly returned output' >&2
    exit 1
fi
test ! -s "$tmp/actual"
grep -Eq '^qmr-mune: runtime:[0-9]+:[0-9]+: QMR custom failure$' "$tmp/error"

printf 'return 42\n' >"$tmp/bad.lua"
if "$runner" "$tmp/bad.lua" >"$tmp/actual" 2>"$tmp/error"; then
    echo 'numeric result unexpectedly accepted' >&2
    exit 1
fi
test ! -s "$tmp/actual"
grep -q 'expected exactly one rendered string' "$tmp/error"

printf 'while true do end\n' >"$tmp/bad.lua"
if "$runner" "$tmp/bad.lua" >"$tmp/actual" 2>"$tmp/error"; then
    echo 'infinite loop unexpectedly returned output' >&2
    exit 1
fi
test ! -s "$tmp/actual"
grep -Eq '^qmr-mune: runtime:[0-9]+:[0-9]+: .*limit' "$tmp/error"

printf 'local private = "PRIVATE-NOT-FOR-STDERR"\nreturn 1 + {}\n' >"$tmp/bad.lua"
if "$runner" "$tmp/bad.lua" >"$tmp/actual" 2>"$tmp/error"; then
    echo 'invalid arithmetic unexpectedly succeeded' >&2
    exit 1
fi
test ! -s "$tmp/actual"
grep -Eq '^qmr-mune: runtime:2:[0-9]+: invalid operands' "$tmp/error"
if grep -q 'PRIVATE-NOT-FOR-STDERR' "$tmp/error"; then
    echo 'runtime diagnostic exposed the first source line' >&2
    exit 1
fi
