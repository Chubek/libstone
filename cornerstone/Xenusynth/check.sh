#!/bin/sh
set -eu

# The repository can be checked out in two layouts:
#
#   book root:     xenusynth/examples/TillyZ.xns, build/xenusynth/xenusynth
#   repository:    examples/TillyZ.xns,          build/xenusynth
#
# Detect which one we are in. BIN may be overridden by the caller (the
# Makefile does this), and the MiniC profile lives beside whichever TillyZ
# path won.
if [ -f examples/TillyZ.xns ]; then
    SPEC=examples/TillyZ.xns
    BIN=${BIN:-build/xenusynth}
else
    SPEC=xenusynth/examples/TillyZ.xns
    if [ -z "${BIN:-}" ]; then
        # A `make -C xenusynth` build lands in xenusynth/build; the older
        # book convention put it under the book-root build directory.
        if [ -x build/xenusynth/xenusynth ]; then
            BIN=build/xenusynth/xenusynth
        else
            BIN=xenusynth/build/xenusynth
        fi
    fi
fi

case "$SPEC" in
    */*) EXAMPLES=${SPEC%/*} ;;
    *)   EXAMPLES=. ;;
esac
MINIC="$EXAMPLES/MiniC.xns"

if [ ! -x "$BIN" ]; then
    echo "xenusynth binary not found or not executable: $BIN" >&2
    echo "build it with: crystal build src/xenusynth.cr -o build/xenusynth" >&2
    exit 1
fi

work=build/check.$$
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT

"$BIN" check "$SPEC"
"$BIN" check "$SPEC" --semantics=denotational
"$BIN" check "$SPEC" --json | grep -q '"ok":true'

run_case() {
    source=$1
    expected=$2
    printf '%s' "$source" > "$work/source.tz"
    actual=$("$BIN" run "$SPEC" --source-file "$work/source.tz")
    test "$actual" = "$expected" || {
        echo "expected $expected, got $actual for $source" >&2
        exit 1
    }
}

run_bytecode_case() {
    source=$1
    expected=$2
    printf '%s' "$source" > "$work/source.tz"
    "$BIN" compile "$SPEC" --source-file "$work/source.tz" > "$work/program.tbc"
    actual=$("$BIN" execute "$work/program.tbc")
    test "$actual" = "$expected" || {
        echo "bytecode expected $expected, got $actual for $source" >&2
        exit 1
    }
}

run_case "" "Unit"
run_case "let x = 2; x + 3;" "5"
run_case "let x = 1; .feature debug on; x; let y = 2; y + x;" "3"
run_case "var n = 0; while (n < 3) { n = n + 1; } n;" "3"
run_case "false && (1 / 0 == 0);" "false"
run_case "true || (1 / 0 == 0);" "true"
run_case "{ let x = 1; { let x = 2; x; } }" "Unit"
run_case "let x = 7; 8; if (true) { 9; } let y = 10;" "8"
run_case "-7 / 3; -7 % 3;" "-1"
printf '%s\n' '//' '/**/ 1 + 2 * 3; /* x */ 7 - 3 - 1;' > "$work/comments.tz"
test "$("$BIN" run "$SPEC" --source-file "$work/comments.tz")" = "3"

run_bytecode_case "let x = 2; x + 3;" "5"
run_bytecode_case "var n = 0; while (n < 3) { n = n + 1; } n;" "3"
run_bytecode_case "false && (1 / 0 == 0);" "false"
run_bytecode_case "let x = 7; 8; if (true) { 9; } let y = 10;" "8"

expect_error() {
    source=$1
    code=$2
    printf '%s' "$source" > "$work/source.tz"
    if "$BIN" run "$SPEC" --source-file "$work/source.tz" > "$work/out" 2> "$work/err"; then
        echo "expected $code for $source" >&2
        exit 1
    fi
    grep -q "$code" "$work/err" || {
        cat "$work/err" >&2
        exit 1
    }
}

expect_error "let x: bool = 1;" "E_TYPE"
expect_error "let x = 1; x = 2;" "E_IMMUTABLE"
expect_error "{ let x = 1; } x;" "E_UNBOUND"
expect_error "let x = 1; var x = 2;" "E_DUPLICATE"
expect_error "1 / 0;" "E_DIV_ZERO"
expect_error "/* open" "E_UNTERMINATED_COMMENT"

cat "$SPEC" > "$work/coverage.xns"
cat >> "$work/coverage.xns" <<'XNS'
coverage for TillyZ
{
    require Program
    require VariableDefinition
    require ExpressionStatement
}
XNS
"$BIN" check "$work/coverage.xns"
printf '%s' 'let x = 2; x + 3;' > "$work/source.tz"
test "$("$BIN" run "$work/coverage.xns" --source-file "$work/source.tz")" = "5"

"$BIN" build "$SPEC" --out "$work/bundle" > "$work/build.out"
crystal build --release "$work/bundle/tillyz.cr" -o "$work/tillyz"
printf '%s' 'let x = 2; x + 3;' > "$work/source.tz"
test "$("$work/tillyz" run "$work/source.tz")" = "5"
test "$("$work/tillyz" compile "$work/source.tz" | "$BIN" execute /dev/stdin)" = "5"

# ---------------------------------------------------------------------------
# MiniC: the C-like profile and the MiniRISC plugin pipeline. The profile is
# owned by a separate plugin, so this section is skipped while the file is
# absent or empty rather than reporting a misleading failure.
# ---------------------------------------------------------------------------

minic_fail() {
    echo "MiniC check failed: $*" >&2
    exit 1
}

minic_run_case() {
    source=$1
    expected=$2
    printf '%s' "$source" > "$work/source.mc"
    actual=$("$BIN" run "$MINIC" --source-file "$work/source.mc") ||
        minic_fail "run failed for: $source"
    test "$actual" = "$expected" ||
        minic_fail "expected $expected, got $actual for: $source"
}

minic_expect_error() {
    source=$1
    code=$2
    printf '%s' "$source" > "$work/source.mc"
    if "$BIN" run "$MINIC" --source-file "$work/source.mc" > "$work/out" 2> "$work/err"; then
        minic_fail "expected $code for: $source"
    fi
    grep -q "$code" "$work/err" ||
        minic_fail "expected $code, stderr was: $(cat "$work/err")"
}

minic_stage() {
    stage=$1
    if ! "$BIN" lower "$MINIC" --source="$minic_source" --stage="$stage" \
            > "$work/minic.$stage"; then
        minic_fail "lower --stage=$stage failed"
    fi
    test -s "$work/minic.$stage" ||
        minic_fail "lower --stage=$stage produced an empty artifact"
}

minic_checks() {
    "$BIN" check "$MINIC" --semantics=denotational ||
        minic_fail "check --semantics=denotational"

    minic_run_case 'int x = 2; x + 3;' '5'
    minic_run_case 'int n = 0; while (n < 3) { n = n + 1; } n;' '3'
    minic_run_case 'int s = 0; for (int i = 0; i < 5; i = i + 1) { s = s + i; } s;' '10'
    minic_run_case 'int x = 0; if (1 < 2) { x = 7; } else { x = 9; } x;' '7'
    minic_run_case 'bool b = true; b && false;' 'false'
    minic_expect_error 'const int x = 1; x = 2;' 'E_IMMUTABLE'

    minic_source='int x = 2; x + 3;'
    if ! "$BIN" lower "$MINIC" --source="$minic_source" > "$work/minic.asm"; then
        minic_fail "lower (emit) failed"
    fi
    grep -q '\.function' "$work/minic.asm" ||
        minic_fail "assembly has no .function directive"
    grep -q 'ret' "$work/minic.asm" ||
        minic_fail "assembly has no ret instruction"

    actual=$("$BIN" emulate - < "$work/minic.asm") ||
        minic_fail "emulate - failed"
    test "$actual" = '5' ||
        minic_fail "emulate expected 5, got $actual"

    minic_stage cfg
    minic_stage isel
    minic_stage schedule
    minic_stage regalloc

    "$BIN" describe --json | grep -Eq 'MiniRISC|minirisc' ||
        minic_fail "describe --json does not mention MiniRISC/minirisc"
}

if [ -s "$MINIC" ]; then
    minic_checks
else
    echo "skipping MiniC checks: $MINIC is missing or empty" >&2
fi

"$BIN" describe --json | grep -q '"coverage"'
echo "xenusynth checks passed"
