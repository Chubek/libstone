#!/bin/sh
# Native ISA variants only run when the OS exposes corresponding CPU flags.
set -eu
cd "$(dirname "$0")/.."
CXX=${CXX:-c++}
BUILD=${BUILD:-build-matrix}
mkdir -p "$BUILD"
build_run(){
    name=$1;shift
    echo "Testing $name"
    "$CXX" -std=c++20 -O1 -Wall -Wextra -Werror -Wno-psabi -DSIMDETTE_TEST_DEFAULT_ONLY "$@" -Iinclude tests/test_portable_simd.cpp -o "$BUILD/$name"
    "$BUILD/$name"
}
build_run scalar -DSIMDETTE_FORCE_SCALAR
build_run portable -DSIMDETTE_FORCE_PORTABLE
case "$(uname -m)" in x86_64|i?86)
    flags=$(grep -m1 '^flags' /proc/cpuinfo 2>/dev/null || :)
    has(){ case " $flags " in *" $1 "*) return 0;; *) return 1;; esac; }
    if has sse2; then build_run sse2 -msse2 -mno-avx;fi
    if has avx; then build_run avx -mavx -mno-avx2;fi
    if has avx2; then build_run avx2 -mavx2 -mno-avx512f;fi
    if has avx512f; then build_run avx512f -mavx512f -mno-avx512bw -mno-avx512dq -mno-avx512vl;fi
    ;;
esac
build_run default
