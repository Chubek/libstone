# Native backend verification

Prerequisite: the 0.2 portable-core patch `Simdette-Portable-SIMD.patch`
(SHA-256 `484827936834663f12225441a88adc42424c523c767b1c6e323d42062c98ef64`)
on libstone master e83e4c474ac698dcecfa7616863465ba8d032c37. This follow-on
patch applies to that result, not directly to the unmodified upstream tree.

Toolchain: Zig 0.14.1 (Clang), static Linux musl executables, QEMU user-mode
10.0.13; host x86-64 GCC. All eleven host Make test suites passed. Native test uses independent per-lane scalar
reference functions and verifies native-path selection, arithmetic, binary
comparisons, saturation, zero-divisor/min-overflow, FMA, reduction, NaNs,
signed zero, exact aliasing, length rejection, capacity, masked indexed
gather/scatter, duplicate scatter order and guard-page boundaries for all
ten signed/unsigned integer and FP lane types.

| Target / CPU | Observed register length | Executed |
|---|---:|---|
| AArch64 NEON Cortex-A72 | 128 bits | PASS |
| AArch64 SVE | 128, 256, 512, 1024, 2048 bits | PASS at each |
| AArch64 SVE2 | 128, 256, 512, 1024, 2048 bits | PASS at each |
| RISC-V RV64GCV | 128, 256, 512, 1024 bits | PASS at each |

QEMU's default SVE vector length can remain 512 bits even when the CPU
maximum is larger; each final run explicitly set the default vector length
via the CPU property. The native test reported 1,200 checked native calls
on NEON, 1,254 on SVE/SVE2, and 1,350 on RVV, per execution. It also checked
real indexed gather/scatter at guard pages. The generated AArch64 assembly
contains SVE vector-indexed predicated LD1W/ST1W, and the RISC-V assembly
contains masked VLUXEI32/64 and ordered VSOXEI32/64 instructions.

A baseline AArch64 executable (without SVE compilation flags) passed
against a Cortex-A72 with NEON selected and an SVE-capable max CPU with
SVE selected. The **same** baseline RV64GC executable (without V compilation
flags) passed on a non-V CPU with fallback and a V-capable CPU with RVV
selected. The separately linked original portable SIMD regression suite
also passed on NEON, SVE2 and RVV. This is native-instruction execution
under emulation, not physical hardware measurement. GCC/MSVC non-host
native backend compilation and real silicon performance remain to be tested.

The native regression source also compiled with Clang `-Wall -Wextra -Werror`
for AArch64 NEON, SVE2 and RV64GCV, and with strict host GCC warnings.
Reproduce with `scripts/check_arm_rvv.sh`. Native ARM/RVV tests and the
runtime-dispatch test are also registered with the normal CMake, Make,
Meson and Ninja test targets and fall back correctly on other host ISAs.
