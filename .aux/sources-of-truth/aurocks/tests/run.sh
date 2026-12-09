#!/bin/sh
# Aurocks regression runner.  Missing target toolchains skip that profile;
# the C profile is mandatory because the generator itself is written in C.
# The Go test is run from a separate directory so the C fixtures in
# $OUT are not visible to the Go package loader.
set -eu
LC_ALL=C
export LC_ALL
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
OUT="$ROOT/../build/aurocks/tests"
BIN="$ROOT/../build/aurocks/aurock"
CC=${CC:-cc}
CXX=${CXX:-g++}
mkdir -p "$OUT"

say() { printf 'ok %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1" >&2; exit 1; }

make -C "$ROOT" >/dev/null

# ---------------------------------------------------------------- data
"$BIN" --version | grep -q '^aurock ' || fail version
"$BIN" examples/calc.g >"$OUT/calc.m4"
grep -q 'm4_define(@@AUROCK_EMIT' "$OUT/calc.m4" && fail 'data must call the profile'
grep -q 'AUROCK_EMIT' "$OUT/calc.m4" || fail 'data lacks emit call'
"$BIN" --dump-tables examples/calc.g >"$OUT/tables.txt"
grep -q 'conflicts' "$OUT/tables.txt" || fail 'dump-tables'
"$BIN" --dump-grammar examples/calc.g >"$OUT/grammar.txt"
grep -q 'expr -> expr' "$OUT/grammar.txt" || fail 'dump-grammar'
say data

# ---------------------------------------------------------------- C
"$BIN" -P C -I profiles examples/calc.g -o "$OUT/calc.c"
"$CC" -std=c11 -Wall -Wextra -I"$OUT" "$ROOT/drivers/calc_c.c" -o "$OUT/calc_c"
[ "$("$OUT/calc_c" '1+2*3' | sed -n '1p')" = 7 ] || fail 'C 1+2*3'
[ "$("$OUT/calc_c" '(1+2)*3' | sed -n '1p')" = 9 ] || fail 'C (1+2)*3'
[ "$("$OUT/calc_c" '10/2-3' | sed -n '1p')" = 2 ] || fail 'C 10/2-3'
"$OUT/calc_c" '1+2*3' | grep -q 'trees=1 ambiguous=0 profile=C' || fail 'C metadata'
"$CC" -std=c11 -Wall -Wextra -I"$OUT" "$ROOT/drivers/scan_c.c" -o "$OUT/scan_c"
"$OUT/scan_c" '1+2*3' | grep -q '^NUM 2$' || fail 'scanner reuse'
say 'scanner reuse'
if "$OUT/calc_c" '1+' >"$OUT/error.out" 2>"$OUT/error.err"; then
    fail 'C must reject 1+'
fi
grep -q 'parse error' "$OUT/error.out" || fail 'C error message'
say C

"$BIN" -P C -I profiles examples/ambig.g -o "$OUT/ambig.c"
"$CC" -std=c11 -Wall -Wextra -I"$OUT" "$ROOT/drivers/ambig_c.c" -o "$OUT/ambig_c"
"$OUT/ambig_c" '1+2*3' | grep -q 'value=9 trees=2 ambiguous=1' || fail 'C ambiguity'
say ambiguity

# ---------------------------------------------------------------- C++
if command -v "$CXX" >/dev/null 2>&1; then
    "$BIN" -P C++ -I profiles examples/calc.g -o "$OUT/calc.cpp"
    "$CXX" -std=c++11 -Wall -Wextra -I"$OUT" "$ROOT/drivers/calc_cpp.cpp" -o "$OUT/calc_cpp"
    [ "$("$OUT/calc_cpp" '1+2*3' | sed -n '1p')" = 7 ] || fail 'C++ 1+2*3'
    "$OUT/calc_cpp" '(1+2)*3' | grep -q 'trees=1 ambiguous=0 profile=C++' || fail 'C++ metadata'
    say C++
else
    printf 'skip C++ (no %s)\n' "$CXX"
fi

# ---------------------------------------------------------------- Python
if command -v python3 >/dev/null 2>&1; then
    "$BIN" -P Python -I profiles examples/calc.g -o "$OUT/calc.py"
    [ "$(PYTHONPATH="$OUT" python3 "$ROOT/drivers/calc_py.py" '1+2*3' | sed -n '1p')" = 7 ] || fail 'Python 1+2*3'
    PYTHONPATH="$OUT" python3 "$ROOT/drivers/calc_py.py" '(1+2)*3' | grep -q 'profile=Python' || fail 'Python metadata'
    say Python
else
    printf 'skip Python\n'
fi

# ---------------------------------------------------------------- Pascal
if command -v fpc >/dev/null 2>&1; then
    "$BIN" -P Pascal -I profiles examples/calc.g -o "$OUT/AurockParser.pas"
    cp "$ROOT/drivers/calc_pascal.pas" "$OUT/calc_pascal.pas"
    ( cd "$OUT" && fpc -Mobjfpc -O2 -vw calc_pascal.pas >/dev/null )
    [ "$("$OUT/calc_pascal" '1+2*3' | sed -n '1p')" = 7 ] || fail 'Pascal 1+2*3'
    "$OUT/calc_pascal" '(1+2)*3' | grep -q 'profile=Pascal' || fail 'Pascal metadata'
    say Pascal
else
    printf 'skip Pascal\n'
fi

# ---------------------------------------------------------------- Go
if command -v gofmt >/dev/null 2>&1; then
    "$BIN" -P Go -I profiles examples/calc.g -o "$OUT/calc.go"
    gofmt -e "$OUT/calc.go" >/dev/null || fail 'Go syntax'
    say 'Go syntax'
    if command -v go >/dev/null 2>&1; then
        # Some distributions put the tools under /usr/lib/go while the
        # default GOROOT points at an empty user directory.
        if [ -d /usr/lib/go ] && \
           [ ! -d "$(go env GOROOT 2>/dev/null)/pkg/tool" ]; then
            GOROOT=/usr/lib/go
            export GOROOT
        fi
        if go tool compile -V >/dev/null 2>&1; then
            GOTEST="$OUT/gotest"
            mkdir -p "$GOTEST"
            cp "$OUT/calc.go" "$GOTEST/calc.go"
            cp "$ROOT/drivers/calc_go_test.go" "$GOTEST/calc_go_test.go"
            ( cd "$GOTEST" && go mod init aurocks >/dev/null 2>&1 || true
              go test -vet=off >/dev/null )
            say 'Go test'
        else
            printf 'skip Go compile (toolchain incomplete)\n'
        fi
    else
        printf 'skip Go compile (no go command)\n'
    fi
else
    printf 'skip Go\n'
fi

printf 'all Aurocks tests passed\n'
