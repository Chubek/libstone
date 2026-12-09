#!/bin/sh
set -eu
LC_ALL=C
export LC_ALL
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BIN="$ROOT/../build/sysml/sysml"
OUT="$ROOT/../build/sysml/tests"
# make test builds all executables with the configured compiler and flags.
"$OUT/frontend" >/dev/null
printf 'ok frontend\n'
"$OUT/typecheck"
"$OUT/eval"
"$OUT/opt"
run_expect() {
    name=$1; expected_status=$2; expected=$3; shift 3
    if "$BIN" "$@" >"$OUT/$name.out" 2>"$OUT/$name.err"; then
        status=0
    else
        status=$?
    fi
    got=$(cat "$OUT/$name.out")
    if [ "$status" -ne "$expected_status" ] || [ "$got" != "$expected" ]; then
        printf 'FAIL %s: expected status %s/output [%s], got %s/[%s]\n' \
            "$name" "$expected_status" "$expected" "$status" "$got" >&2
        cat "$OUT/$name.err" >&2
        exit 1
    fi
    if [ "$expected_status" -eq 0 ] && [ -s "$OUT/$name.err" ]; then
        printf 'FAIL %s: unexpected diagnostic\n' "$name" >&2
        cat "$OUT/$name.err" >&2
        exit 1
    fi
    printf 'ok %s\n' "$name"
}
run_error() {
    error_name=$1; error_status=$2; message=$3; shift 3
    run_expect "$error_name" "$error_status" '' "$@"
    if ! grep -Fq -- "$message" "$OUT/$error_name.err"; then
        printf 'FAIL %s: missing diagnostic [%s]\n' "$error_name" "$message" >&2
        cat "$OUT/$error_name.err" >&2
        exit 1
    fi
}
run_expect factorial 0 '120' "$ROOT/examples/factorial.sysml"
run_expect option 0 '42' "$ROOT/examples/option.sysml"
run_expect pointer 0 '42' "$ROOT/examples/pointer.sysml"
run_expect capstone 0 '42
42' "$ROOT/examples/capstone.sysml"
run_expect frontend-tour 0 '120
120' "$ROOT/examples/frontend-tour.sysml"
run_expect frontend-scope 11 '20' "$ROOT/examples/frontend-scope.sysml"

"$BIN" --dump-ast "$ROOT/examples/factorial.sysml" >"$OUT/factorial.ast"
"$BIN" --dump-ast "$ROOT/examples/factorial.sysml" >"$OUT/factorial-again.ast"
cmp "$OUT/factorial.ast" "$OUT/factorial-again.ast"
grep -Fq '(call fact 5)' "$OUT/factorial.ast"
printf 'ok dump-ast\n'
run_expect check 0 '' --check "$ROOT/examples/factorial.sysml"

# The checker rejects unbound names and type mismatches before execution.
printf 'fn main() -> int = missing;\n' >"$OUT/unbound.sysml"
run_error check-unbound 1 "unbound name 'missing'" --check "$OUT/unbound.sysml"
"$BIN" --dump-ast "$OUT/unbound.sysml" >"$OUT/unbound.ast"
grep -Fq 'missing' "$OUT/unbound.ast"
run_error unbound 1 "unbound name 'missing'" "$OUT/unbound.sysml"
printf 'fn main() -> int = true;\n' >"$OUT/type-mismatch.sysml"
run_error check-type-mismatch 1 'type mismatch' --check "$OUT/type-mismatch.sysml"
run_error main-type 1 'type mismatch' "$OUT/type-mismatch.sysml"
printf 'fn main() -> int = 7;\n' >"$OUT/status.sysml"
run_expect main-status 7 '' "$OUT/status.sysml"
printf 'fn main() = ();\n' >"$OUT/unit.sysml"
run_expect main-unit 0 '' "$OUT/unit.sysml"
printf 'fn main() -> int = 1 / 0;\n' >"$OUT/division.sysml"
run_error division 1 'runtime error: line 1:20: division by zero' "$OUT/division.sysml"
printf 'extern fn host() -> int; fn main() -> int = host();\n' >"$OUT/extern.sysml"
run_error extern-boundary 1 "unbound variable 'host'" "$OUT/extern.sysml"

# Every parsing mode rejects malformed input and embedded source NUL.
printf 'fn main( = 1;\n' >"$OUT/bad.sysml"
printf 'fn main() = 0;\000fn hidden() = 1;\n' >"$OUT/nul.sysml"
for mode in run dump-ast check; do
    if [ "$mode" = run ]; then set --; else set -- "--$mode"; fi
    run_error "malformed-$mode" 1 "$OUT/bad.sysml:1:" "$@" "$OUT/bad.sysml"
    grep -Fq 'expected' "$OUT/malformed-$mode.err"
    run_error "nul-$mode" 1 'embedded NUL' "$@" "$OUT/nul.sysml"
done
run_error missing-file 1 'No such file or directory' --check "$OUT/no-such-file.sysml"
run_error directory 1 'Is a directory' --check "$ROOT/examples"
{
    printf '/*'
    awk 'BEGIN { for (i=0; i<10000; i++) printf "x" }'
    printf '*/\r\nfn main() -> int = { print_int(42); 0 };\r\n'
} >"$OUT/large.sysml"
run_expect large-source 0 '42' "$OUT/large.sysml"

# Backends reject the request before parsing and never write partial output.
run_error emit-c 2 'C emitter backend is specified but not built' --emit-c "$ROOT/examples/factorial.sysml"
run_error vm 2 'VM backend is specified but not built' --vm "$ROOT/examples/factorial.sysml"
run_error emit-c-before-read 2 'C emitter backend' --emit-c "$OUT/no-such-file.sysml"
run_error vm-before-read 2 'VM backend' --vm "$OUT/no-such-file.sysml"
run_error no-arguments 2 'usage: sysml'
run_error unknown-option 2 'unknown option --unknown' --unknown
run_error multiple-files 2 'expected exactly one source file' "$OUT/unit.sysml" "$OUT/status.sysml"
run_error multiple-modes 2 'select only one mode' --dump-ast --check "$OUT/unit.sysml"
run_error masked-backend 2 'select only one mode' --vm --check "$OUT/unit.sysml"
"$BIN" --help >"$OUT/help.txt"
for flag in --dump-ast --check --emit-c --vm --version; do
    grep -Fq -- "$flag" "$OUT/help.txt"
done
grep -Fq 'type-check' "$OUT/help.txt"
printf 'ok help\n'
run_expect version 0 'sysml 0.1' --version
run_expect option-terminator 0 '' --check -- "$OUT/unit.sysml"
# The terminator also permits a source name beginning with '-'.
cp "$OUT/unit.sysml" "$OUT/-unit.sysml"
(cd "$OUT" && "$BIN" --check -- -unit.sysml)
printf 'ok dash-filename\n'
