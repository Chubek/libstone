#!/bin/sh
# transpile_check.sh - tcl2c round trip: transpile, build, run, verify.
# Usage: transpile_check.sh <tcl2c> <include dir> <libxtl.a> [cc flags]
# Fails loudly on any mismatch; never silent.
set -u
TCL2C="$1"; INC="$2"; LIBXTL="$3"; shift 3
# Remaining arguments (if any) are extra cc flags, e.g. sanitizers when
# the libraries under test were built with them.
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT INT TERM

"$TCL2C" -e 'puts [expr {20+22}]' -o "$work/prog.c" || exit 1
grep -q "xtl.h" "$work/prog.c" || { echo "missing xtl.h include"; exit 1; }
if grep -q "#include <tcl.h>" "$work/prog.c"; then echo "unexpected tcl.h include"; exit 1; fi
# shellcheck disable=SC2086
cc "$@" -I"$INC" "$work/prog.c" "$LIBXTL" -o "$work/prog" \
    -ldl -lpthread -lm -lstdc++ || exit 1
out=$("$work/prog") || exit 1
[ "$out" = "42" ] || { echo "wrong output: $out"; exit 1; }

"$TCL2C" -e 'puts hi' --ansic -o "$work/proga.c" || exit 1
if grep -q "//" "$work/proga.c"; then echo "ansic output has // comments"; exit 1; fi
# shellcheck disable=SC2086
cc "$@" -std=gnu89 -c "$work/proga.c" -o "$work/proga.o" -I"$INC" || exit 1

"$TCL2C" -e 'puts [list $argc $argv]; puts {a??b Café}' -o "$work/argv.c" || exit 1
cc "$@" -std=c17 -Wall -Wextra -Werror -I"$INC" "$work/argv.c" "$LIBXTL" -o "$work/argv" \
    -ldl -lpthread -lm -lstdc++ || exit 1
out=$("$work/argv" 'two words' ';literal') || exit 1
expected=$(printf '2 {{two words} {;literal}}\na??b Café')
[ "$out" = "$expected" ] || { echo "wrong argv output: $out"; exit 1; }

echo "transpile check passed"
