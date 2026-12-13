#!/bin/sh
# Dynamo baseline evidence runner.
#
# Configures, builds and tests the standalone Dynamo project from a worktree
# root, then prints a machine-readable key=value summary on stdout.
#
#   tools/evidence/baseline.sh BUILD_DIR [JOBS]
#
# BUILD_DIR  scratch directory for the CMake build tree (created if absent).
# JOBS       parallel build jobs (default: 6).
#
# Guarantees:
#   * exits non-zero if configure, build or any test fails;
#   * a skip is counted as a skip, never as a pass;
#   * performs no network access (FetchContent/ExternalProject disconnected);
#   * the only thing written outside BUILD_DIR is nothing at all.
#
# stdout is a key=value block suitable for `eval` or grep. Human-readable
# progress goes to stderr, so `baseline.sh B > summary.env` still works.

set -eu

PROG=baseline.sh

die() {
    printf '%s: %s\n' "$PROG" "$*" >&2
    exit 2
}

usage() {
    cat <<'EOF'
Dynamo baseline evidence runner.

Configures, builds and tests the standalone Dynamo project from a worktree
root, then prints a machine-readable key=value summary on stdout.

  baseline.sh BUILD_DIR [JOBS]

BUILD_DIR  scratch directory for the CMake build tree (created if absent).
JOBS       parallel build jobs (default: 6).

Guarantees:
  * exits non-zero if configure, build or any test fails;
  * a skip is counted as a skip, never as a pass;
  * performs no network access (FetchContent fully disconnected);
  * writes only inside BUILD_DIR.

stdout is a key=value block suitable for grep or eval. Human-readable progress
goes to stderr, so `baseline.sh B > summary.env` still works. Logs are kept in
BUILD_DIR/evidence/.
EOF
}

case "${1:-}" in
    -h|--help|'') usage; [ -n "${1:-}" ] && exit 0 || exit 2 ;;
esac

BUILD_DIR=$1
JOBS=${2:-6}
case "$JOBS" in
    ''|*[!0-9]*) die "JOBS must be a positive integer, got '$JOBS'" ;;
esac
[ "$JOBS" -gt 0 ] || die "JOBS must be a positive integer, got '$JOBS'"

# --- locate the source tree -------------------------------------------------
# Accept either a worktree root (<root>/cornerstone/Dynamo/host) or the
# Dynamo directory itself (<dynamo>/host). Both must have host/CMakeLists.txt.
if [ -n "${DYNAMO_ROOT:-}" ]; then
    ROOT=$DYNAMO_ROOT
elif [ -f "$PWD/cornerstone/Dynamo/host/CMakeLists.txt" ]; then
    ROOT=$PWD
elif [ -f "$PWD/host/CMakeLists.txt" ]; then
    ROOT=$(cd "$PWD/../.." && pwd -P)
else
    die "not a Dynamo worktree root: no cornerstone/Dynamo/host/CMakeLists.txt or host/CMakeLists.txt in $PWD (set DYNAMO_ROOT)"
fi

SRC=$ROOT/cornerstone/Dynamo/host
[ -f "$SRC/CMakeLists.txt" ] || die "missing $SRC/CMakeLists.txt"

mkdir -p "$BUILD_DIR" || die "cannot create build dir $BUILD_DIR"
BUILD_DIR=$(cd "$BUILD_DIR" && pwd -P)
EVID=$BUILD_DIR/evidence
mkdir -p "$EVID"
CONFIGURE_LOG=$EVID/configure.log
BUILD_LOG=$EVID/build.log
CTEST_LOG=$EVID/ctest.log
# Do not report counts from a previous run if this run stops before testing.
: > "$CONFIGURE_LOG"
: > "$BUILD_LOG"
: > "$CTEST_LOG"

say() { printf '# %s\n' "$*" >&2; }
first_line() { "$@" 2>/dev/null | head -1 || true; }

# --- versions ---------------------------------------------------------------
REVISION=$(git -C "$ROOT" rev-parse HEAD 2>/dev/null || echo unknown)
BRANCH=$(git -C "$ROOT" branch --show-current 2>/dev/null || echo unknown)
CC_VERSION=$(first_line cc --version)
CXX_VERSION=$(first_line c++ --version)
CMAKE_VERSION=$(first_line cmake --version)
PYTHON_VERSION=$(first_line python3 --version)
PCONFIG_VERSION=$(first_line pkg-config --version)
JSONCPP_VERSION=$(pkg-config --modversion jsoncpp 2>/dev/null || echo unknown)
if command -v z3 >/dev/null 2>&1; then
    Z3_VERSION=$(first_line z3 --version)
else
    Z3_VERSION=absent
fi
KERNEL=$(uname -sr)
MACHINE=$(uname -m)
CORES=$( (nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 0) | head -1)

# --- configure --------------------------------------------------------------
say "configure: $SRC -> $BUILD_DIR"
# FETCHCONTENT_FULLY_DISCONNECTED makes the no-network promise explicit: nothing
# in this build graph uses FetchContent, so the flag changes no behaviour.
configure_rc=0
cmake -S "$SRC" -B "$BUILD_DIR" \
      -DBUILD_TESTING=ON \
      -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
      > "$CONFIGURE_LOG" 2>&1 || configure_rc=$?

build_rc=1
test_rc=1
if [ "$configure_rc" -eq 0 ]; then
    say "build: --parallel $JOBS"
    build_rc=0
    cmake --build "$BUILD_DIR" --parallel "$JOBS" > "$BUILD_LOG" 2>&1 || build_rc=$?
fi

if [ "$configure_rc" -eq 0 ] && [ "$build_rc" -eq 0 ]; then
    say "test: ctest"
    test_rc=0
    ctest --test-dir "$BUILD_DIR" --output-on-failure > "$CTEST_LOG" 2>&1 || test_rc=$?
fi

# --- counts -----------------------------------------------------------------
TOTAL=0
PASS=0
FAIL=0
SKIP=0
TIMEOUT=0
NOTRUN=0
OTHER=0

if [ -s "$CTEST_LOG" ]; then
    # One summary line per test looks like:
    #    12/75 Test #12: dynamo.register-vm ....   Passed    0.02 sec
    # and a failure line carries ***Failed / ***Timeout / ***Not Run / ***Skipped.
    # Counting these lines (rather than "out of N" plus status keywords) avoids
    # double counting the failing tests listed again under "The following tests
    # FAILED:".
    set -- $(awk '
        /^ *[0-9]+\/[0-9]+ +Test +#[ ]*[0-9]+:/ {
            n++
            if ($0 ~ /\*\*\*Skipped/ || $0 ~ / Skipped /)        skip++
            else if ($0 ~ /\*\*\*Not Run/ || $0 ~ / Not Run /)   notrun++
            else if ($0 ~ /\*\*\*Timeout/ || $0 ~ / Timeout /)   timeout++
            else if ($0 ~ /\*\*\*Failed/  || $0 ~ / Failed /)    fail++
            else if ($0 ~ / Passed /)                            pass++
            else                                                 other++
        }
        END { printf "%d %d %d %d %d %d %d\n", n+0, pass+0, fail+0, skip+0, timeout+0, notrun+0, other+0 }
    ' "$CTEST_LOG")
    TOTAL=$1 PASS=$2 FAIL=$3 SKIP=$4 TIMEOUT=$5 NOTRUN=$6 OTHER=$7
fi

# Report the count CMake registered, to catch a test that never produced a line.
REGISTERED=0
if [ -f "$BUILD_DIR/CTestTestfile.cmake" ]; then
    REGISTERED=$(ctest --test-dir "$BUILD_DIR" -N 2>/dev/null \
        | sed -n 's/^Total Tests: *\([0-9][0-9]*\)$/\1/p' | head -1)
    REGISTERED=${REGISTERED:-0}
fi

# --- verdict ----------------------------------------------------------------
RESULT=PASS
if [ "$configure_rc" -ne 0 ] || [ "$build_rc" -ne 0 ] || [ "$test_rc" -ne 0 ]; then
    RESULT=FAIL
elif [ "$FAIL" -ne 0 ] || [ "$TIMEOUT" -ne 0 ] || [ "$NOTRUN" -ne 0 ] || [ "$OTHER" -ne 0 ]; then
    RESULT=FAIL
elif [ "$TOTAL" -eq 0 ]; then
    RESULT=FAIL
elif [ "$REGISTERED" -ne 0 ] && [ "$REGISTERED" -ne "$TOTAL" ]; then
    RESULT=FAIL
fi
[ "$RESULT" = PASS ] || say "FAILED — see $CONFIGURE_LOG $BUILD_LOG $CTEST_LOG"

# --- machine-readable summary ----------------------------------------------
printf '# dynamo baseline evidence v1\n'
printf 'revision=%s\n'         "$REVISION"
printf 'branch=%s\n'           "$BRANCH"
printf 'root=%s\n'             "$ROOT"
printf 'source=%s\n'           "$SRC"
printf 'build_dir=%s\n'        "$BUILD_DIR"
printf 'platform=%s\n'         "$MACHINE"
printf 'kernel=%s\n'           "$KERNEL"
printf 'cores=%s\n'            "$CORES"
printf 'compiler.cc=%s\n'      "$CC_VERSION"
printf 'compiler.cxx=%s\n'     "$CXX_VERSION"
printf 'cmake=%s\n'            "$CMAKE_VERSION"
printf 'pkg_config=%s\n'       "$PCONFIG_VERSION"
printf 'jsoncpp=%s\n'          "$JSONCPP_VERSION"
printf 'python=%s\n'           "$PYTHON_VERSION"
printf 'z3=%s\n'               "$Z3_VERSION"
printf 'configure_rc=%s\n'     "$configure_rc"
printf 'build_rc=%s\n'         "$build_rc"
printf 'ctest_rc=%s\n'         "$test_rc"
printf 'tests.registered=%s\n' "$REGISTERED"
printf 'tests.total=%s\n'      "$TOTAL"
printf 'tests.passed=%s\n'     "$PASS"
printf 'tests.failed=%s\n'     "$FAIL"
printf 'tests.skipped=%s\n'    "$SKIP"
printf 'tests.timeout=%s\n'    "$TIMEOUT"
printf 'tests.not_run=%s\n'    "$NOTRUN"
printf 'tests.other=%s\n'      "$OTHER"
printf 'result=%s\n'           "$RESULT"

[ "$RESULT" = PASS ] || exit 1
exit 0
