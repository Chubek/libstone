#!/bin/sh
# Focused compilation of the checker suite, also included in make test.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
OUT="$ROOT/../build/sysml/tests"
mkdir -p "$OUT"
CC=${CC:-cc}
"$CC" -std=c11 -Wall -Wextra -Werror -pedantic -I"$ROOT/include" \
    "$ROOT/tests/typecheck.c" "$ROOT/src/arena.c" "$ROOT/src/lexer.c" \
    "$ROOT/src/ast.c" "$ROOT/src/parser.c" "$ROOT/src/types.c" \
    "$ROOT/src/typecheck.c" -o "$OUT/typecheck-focused"
"$OUT/typecheck-focused"
