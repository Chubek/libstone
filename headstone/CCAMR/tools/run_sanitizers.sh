#!/bin/sh
# Development-only sanitizer gate: address+undefined instrumentation.
#
# Usage: tools/run_sanitizers.sh [BUILD_DIR]
#   BUILD_DIR defaults to build-asan.
#   CCAMR_WITH_FUZZ=1 also configures and runs the bounded libFuzzer smoke CTests
#   (requires clang; GCC has no libFuzzer).
#
# Every first-party test executable and header check is instrumented. The
# exported Headstone::CCAMR interface target stays sanitizer-free, so this never
# leaks into a consumer build.
set -eu

build_dir=${1:-build-asan}
jobs=${JOBS:-4}

cxx=${CXX:-c++}
if [ "${CCAMR_WITH_FUZZ:-0}" = "1" ]; then
  case "$cxx" in
    *clang*) fuzz=ON ;;
    *) echo "CCAMR_WITH_FUZZ=1 requires CXX=clang++ (libFuzzer)" >&2; exit 2 ;;
  esac
else
  fuzz=OFF
fi

cmake -S . -B "$build_dir" \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCCAMR_STRICT=ON \
  -DCCAMR_SANITIZE=address,undefined \
  -DCCAMR_BUILD_FUZZERS="$fuzz" \
  -DBUILD_TESTING=ON
cmake --build "$build_dir" -j "$jobs"

# Fail the run on the first sanitizer finding instead of merely printing it.
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1:halt_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ctest --test-dir "$build_dir" --output-on-failure

echo "sanitizer gate passed: $build_dir"
