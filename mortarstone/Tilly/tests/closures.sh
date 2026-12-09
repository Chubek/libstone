#!/bin/sh
set -eu
tilly=$1
root=$2
fixture=$root/examples/Closures.tly
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

"$tilly" check "$fixture" >"$tmp/out"
printf 'OK\n' >"$tmp/expected"
cmp "$tmp/out" "$tmp/expected"
"$tilly" run "$fixture" >"$tmp/out"
printf '7\n42\n21\n8\n' >"$tmp/expected"
cmp "$tmp/out" "$tmp/expected"

reject() {
    diagnostic=$1
    shift
    if "$tilly" "$@" >"$tmp/out" 2>"$tmp/error"; then
        echo "unexpected success: $*" >&2
        exit 1
    fi
    grep -F "$diagnostic" "$tmp/error" >/dev/null || { cat "$tmp/error" >&2; exit 1; }
}

sed 's/captures: "put, read"/captures: "put, missing"/' "$fixture" >"$tmp/bad.tly"
reject 'unknown closure capture missing' check "$tmp/bad.tly"
sed 's/params: "next"/params: "n"/' "$fixture" >"$tmp/bad.tly"
reject 'duplicate closure binding n' check "$tmp/bad.tly"
sed 's/C:Call(name: pair) { Expr:Eval{42}; }/C:Call(name: pair)/' "$fixture" >"$tmp/bad.tly"
reject 'closure argument count mismatch' run "$tmp/bad.tly"
sed 's/C:Set(name: n) { Expr:Eval{7}; }/C:Set(name: n) { C:Get{reader}; }/' "$fixture" >"$tmp/bad.tly"
reject 'requires a scalar of the binding' run "$tmp/bad.tly"
reject 'CLI procedure cannot return a Closure' run "$fixture" make_pair
