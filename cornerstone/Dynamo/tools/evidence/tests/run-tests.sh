#!/bin/sh
# Exercise reuse of a build directory after configure fails.
set -eu
runner=$(cd "$(dirname "$0")/.." && pwd)/baseline.sh
scratch=$(mktemp -d "${TMPDIR:-/tmp}/dynamo-evidence-tests.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
root=$scratch/root
src=$root/cornerstone/Dynamo/host
build=$scratch/build
mkdir -p "$src"
cat > "$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(evidence_test NONE)
include(CTest)
add_test(NAME pass COMMAND "${CMAKE_COMMAND}" -E true)
EOF
DYNAMO_ROOT=$root sh "$runner" "$build" 1 > "$scratch/first"
grep -q '^tests.passed=1$' "$scratch/first"
cat > "$src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
message(FATAL_ERROR "intentional failure")
EOF
if DYNAMO_ROOT=$root sh "$runner" "$build" 1 > "$scratch/second"; then
    echo "expected configure failure" >&2
    exit 1
fi
grep -q '^tests.total=0$' "$scratch/second"
grep -q '^tests.passed=0$' "$scratch/second"
grep -q '^result=FAIL$' "$scratch/second"
if DYNAMO_ROOT=$root sh "$runner" "$build" 0 > /dev/null 2>&1; then
    echo "expected zero jobs to be rejected" >&2
    exit 1
fi
echo "evidence regression tests passed"
