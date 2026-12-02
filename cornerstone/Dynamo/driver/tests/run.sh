#!/bin/sh
# Dynamo driver test suite. Uses /mnt/warble/tempdir/opencode as scratch space
# (never /tmp). Run from anywhere: sh driver/tests/run.sh
set -u

DRIVER_DIR=$(cd "$(dirname "$0")/.." && pwd)
ROOT=${DYNAMO_TEST_ROOT:-/mnt/warble/tempdir/opencode/dynamo-driver-tests}
EXAMPLES=$(cd "$DRIVER_DIR/.." && pwd)/examples

rm -rf "$ROOT"
mkdir -p "$ROOT"

pass=0
fail=0

ok()   { printf 'ok   %s\n' "$1"; pass=$((pass + 1)); }
bad()  { printf 'FAIL %s\n' "$1"; fail=$((fail + 1)); }
# expect_ok <name> <cmd...>
expect_ok() {
    name=$1; shift
    if "$@" >/dev/null 2>&1; then ok "$name"; else bad "$name"; fi
}
expect_fail() {
    name=$1; shift
    if "$@" >/dev/null 2>&1; then bad "$name"; else ok "$name"; fi
}

printf -- '---- build ----\n'
expect_ok 'build.sh compiles dynamo-init' sh "$DRIVER_DIR/build.sh"

printf -- '---- 1. init produces a schema-valid clean project ----\n'
P1="$ROOT/bare"
expect_ok 'init creates project dir and Dynamo.toml' \
    "$DRIVER_DIR/dynamo" init --name demo --ir-kind linear "$P1"
expect_ok 'generated TOML validates against dynamo-ir/v1 schema' \
    python3 "$DRIVER_DIR/tests/schema-validate.py" "$P1/Dynamo.toml"
expect_fail 'init refuses to overwrite an existing Dynamo.toml' \
    "$DRIVER_DIR/dynamo" init --name demo "$P1"

printf -- '---- 2. init with a scaffold script ----\n'
P2="$ROOT/scaffolded"
expect_ok 'init runs scaffold script through its shebang' \
    "$DRIVER_DIR/dynamo" init \
        --scaffold-script "$DRIVER_DIR/tests/scaffold-example.sh" \
        --name stackdemo --ir-kind stack_vm "$P2"
test -f "$P2/facets/ir.stackdemo.lua" &&
    ok 'scaffold script created files via DYNAMO_PROJECT_DIR' ||
    bad 'scaffold script created files via DYNAMO_PROJECT_DIR'
grep -q 'homoiconic = "contracts/homoiconic.scm"' "$P2/Dynamo.toml" &&
    ok 'scaffold-provided keys override defaults in Dynamo.toml' ||
    bad 'scaffold-provided keys override defaults in Dynamo.toml'
grep -q 'name = "stackdemo"' "$P2/Dynamo.toml" &&
    ok 'wrapper defaults feed the scaffold context' ||
    bad 'wrapper defaults feed the scaffold context'
expect_ok 'scaffolded project passes dynamo check (schema + files)' \
    "$DRIVER_DIR/dynamo" check "$P2"

printf -- '---- 3. malformed TOML is rejected ----\n'
P3="$ROOT/badtoml"
mkdir -p "$P3"
printf 'schema = "dynamo.ir/v1"\nthis is ]]] not toml\n' > "$P3/Dynamo.toml"
expect_fail 'check rejects unparseable TOML' "$DRIVER_DIR/dynamo" check "$P3"

printf -- '---- 4. schema rejects malformed documents ----\n'
P4="$ROOT/unknownkey"
mkdir -p "$P4"
{
    cat "$P1/Dynamo.toml"
    printf '\n[ir]\nbogus_key = 1\n'
} > "$P4/Dynamo.toml"
expect_fail 'check rejects unknown keys (additionalProperties)' \
    "$DRIVER_DIR/dynamo" check "$P4"

P5="$ROOT/badkind"
mkdir -p "$P5"
sed 's/^kind = "linear"/kind = "Matrix"/' "$P1/Dynamo.toml" > "$P5/Dynamo.toml"
expect_fail 'check rejects an out-of-vocabulary ir.kind' \
    "$DRIVER_DIR/dynamo" check "$P5"

P6="$ROOT/badserial"
mkdir -p "$P6"
sed 's/serialisation = .*/serialisation = ["sexp", "xml"]/' \
    "$P1/Dynamo.toml" > "$P6/Dynamo.toml"
expect_fail 'check rejects an unknown serialisation target' \
    "$DRIVER_DIR/dynamo" check "$P6"

P7="$ROOT/badbench"
mkdir -p "$P7"
sed 's/^enabled = false/enabled = "no"/' "$P1/Dynamo.toml" > "$P7/Dynamo.toml"
expect_fail 'check rejects a non-boolean benchmark.enabled' \
    "$DRIVER_DIR/dynamo" check "$P7"

P8="$ROOT/missingref"
mkdir -p "$P8"
cp "$P1/Dynamo.toml" "$P8/Dynamo.toml"
expect_fail 'check rejects a project whose referenced files are absent' \
    "$DRIVER_DIR/dynamo" check "$P8"

printf -- '---- 5. dynamo check passes on every example project ----\n'
for d in "$EXAMPLES"/*/; do
    expect_ok "check passes $(basename "$d")" "$DRIVER_DIR/dynamo" check "$d"
done

printf -- '---- results ----\n'
printf 'passed: %d  failed: %d\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
