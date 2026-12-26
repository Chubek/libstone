#!/bin/sh
# Execute real NEON, SVE/SVE2 and RVV instructions under QEMU user-mode
# emulation. No privileged binfmt registration; Zig 0.14.1 + QEMU 10 used.
set -eu
cd "$(dirname "$0")/.."
ZIG=${ZIG:-zig}
QA=${QEMU_AARCH64:-qemu-aarch64}
QR=${QEMU_RISCV64:-qemu-riscv64}
BUILD=${BUILD:-build-arm-rvv}
mkdir -p "$BUILD"
arm_base=generic+neon
riscv_base=generic_rv64+m+a+f+d+c
arm_build(){
    "$ZIG" c++ -std=c++20 -O1 -static -target aarch64-linux-musl -mcpu="$1" -Iinclude "$2" "$3" -o "$BUILD/$4"
}
rv_build(){
    "$ZIG" c++ -std=c++20 -O1 -static -target riscv64-linux-musl -mcpu="$1" -Iinclude "$2" "$3" -o "$BUILD/$4"
}
arm_build "$arm_base+crc" tests/test_native_arm_rvv.cpp -DSIMDETTE_REQUIRE_NATIVE neon
"$QA" -cpu cortex-a72 "$BUILD/neon"
arm_build generic+sve tests/test_native_arm_rvv.cpp -DSIMDETTE_REQUIRE_NATIVE sve
arm_build generic+sve+sve2 tests/test_native_arm_rvv.cpp -DSIMDETTE_REQUIRE_NATIVE sve2
for name in sve sve2; do
    for vq in 1 2 4 8 16; do
        bytes=$((16*vq))
        "$QA" -cpu "max,sve-max-vq=$vq,sve-default-vector-length=$bytes" "$BUILD/$name"
    done
done
rv_build "$riscv_base+v" tests/test_native_arm_rvv.cpp -DSIMDETTE_REQUIRE_NATIVE rvv
for vl in 128 256 512 1024; do
    "$QR" -cpu "rv64,v=true,vlen=$vl,elen=64,vext_spec=v1.0" "$BUILD/rvv"
done
# Same baseline executables on CPU models with and without scalable vectors.
arm_build "$arm_base" tests/test_runtime_arm_rvv.cpp -DSIMDETTE_BASELINE_TEST runtime_arm
"$QA" -cpu cortex-a72 "$BUILD/runtime_arm" neon
"$QA" -cpu max,sve-max-vq=4 "$BUILD/runtime_arm" sve
rv_build "$riscv_base" tests/test_runtime_arm_rvv.cpp -DSIMDETTE_BASELINE_TEST runtime_rv
"$QR" -cpu rv64,v=false "$BUILD/runtime_rv" no-rvv
"$QR" -cpu rv64,v=true,vlen=256,elen=64,vext_spec=v1.0 "$BUILD/runtime_rv" rvv
# The previous comprehensive portable suite also exercises each target's
# default fixed-batch facade, now connected to these actual native leaves.
arm_build "$arm_base+crc" tests/test_portable_simd.cpp -DSIMDETTE_TEST_DEFAULT_ONLY portable_neon
"$QA" -cpu cortex-a72 "$BUILD/portable_neon"
arm_build generic+sve+sve2 tests/test_portable_simd.cpp -DSIMDETTE_TEST_DEFAULT_ONLY portable_sve
"$QA" -cpu max,sve-max-vq=4 "$BUILD/portable_sve"
rv_build "$riscv_base+v" tests/test_portable_simd.cpp -DSIMDETTE_TEST_DEFAULT_ONLY portable_rvv
"$QR" -cpu rv64,v=true,vlen=512,elen=64,vext_spec=v1.0 "$BUILD/portable_rvv"
