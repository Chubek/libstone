#!/bin/sh
# Compile real target-specific functions without linking or executing them.
set -eu
cd "$(dirname "$0")/.."
ZIG=${ZIG:-zig}
BUILD=${BUILD:-build-cross}
mkdir -p "$BUILD"
for spec in \
 'arm-neon|arm-linux-gnueabihf|cortex_a9+neon' \
 'aarch64-neon|aarch64-linux-gnu|generic+neon' \
 'aarch64-sve|aarch64-linux-gnu|generic+sve+sve2' \
 'riscv-v|riscv64-linux-gnu|generic_rv64+v' \
 'wasm|wasm32-wasi|generic+simd128' \
 'power-vsx|powerpc64le-linux-gnu|pwr8' \
 'zvector|s390x-linux-gnu|z13' \
 'loongarch|loongarch64-linux-gnu|la464' \
 'mips-msa|mips64el-linux-muslabi64|mips64r6+msa' \
 'windows|x86_64-windows-gnu|x86_64' \
 'clang-linux|x86_64-linux-gnu|x86_64'
do
    name=${spec%%|*}; rest=${spec#*|}; target=${rest%%|*}; cpu=${rest#*|}
    echo "Compiling $name"
    "$ZIG" c++ -std=c++20 -O2 -target "$target" -mcpu="$cpu" -Iinclude -c tests/cross_compile.cpp -o "$BUILD/$name.o"
done
