# Verification

Base: libstone master `e83e4c474ac698dcecfa7616863465ba8d032c37`.

## Executed on x86-64

- GCC 14.2 / CMake 3.31.6, Release: nine CTest suites, including the original
  linalg vector/matrix/invariant suites (5,004 inputs), memory/math/traits
  and comprehensive regressions, plus the portable SIMD suite.
- POSIX Make check passed all nine suites. The CMake SDK was installed and
  relocated to a different prefix; an independent find_package consumer
  built and ran the data example.
- Seven explicit compile-and-run variants: scalar, portable storage, SSE2
  baseline, AVX (without AVX2), AVX2 (without AVX-512), AVX-512F-only
  (no BW/DQ/VL), and host native. The general suite covers all named tags
  via emulation when disabled, 10 lane types, differential modular
  arithmetic, NaNs, signed zero, saturation, masks, shuffle, guard-page
  tails, indexing, compression, UTF-8/hex/base64 and CRC32C.
- All 65,536 binary16 encodings and all 65,536 bfloat16 encodings were
  round-tripped (NaNs permitted to quiet); exhaustive 65,536 signed
  8-bit input pairs for saturating add/subtract/multiply.
- AddressSanitizer and UndefinedBehaviorSanitizer default-tag test passed
  (leak detection disabled for the executor).
- Local CRC32C known answer `123456789 -> e3069283` and incremental
  equivalence; byte search/count backends compared to independent scalar
  standard-library oracles for 160 lengths and four needles.
- Original examples and new data example compiled and executed; all four
  benchmarks built. One illustrative, unpinned test of 16 MiB byte counting
  on this host returned matching counts and ~0.66 / 4.92 / 34.19 / 48.87 GB/s
  for scalar/SSE2/AVX2/AVX512BW respectively. These are local observations,
  not a general performance claim.

## Cross-compiled

Zig 0.14.1 (Clang-based), `-std=c++20 -O2 -c`, compiled actual functions
instantiating uint8/int64/float32/float64 batches, comparison/select,
multiply/add, byte-count dispatch and scalable u32/f32 additions for:

| Target | CPU / ISA | Result |
|---|---|---|
| arm-linux-gnueabihf | cortex_a9+neon | compiled ARM object |
| aarch64-linux-gnu | generic+neon | compiled AArch64 object |
| aarch64-linux-gnu | generic+sve+sve2 | compiled AArch64 object |
| riscv64-linux-gnu | generic_rv64+v | compiled RISC-V object |
| wasm32-wasi | generic+simd128 | compiled WASM object |
| powerpc64le-linux-gnu | pwr8 | compiled ELFv2 Power object |
| s390x-linux-gnu | z13 | compiled big-endian S/390 object |
| loongarch64-linux-gnu | la464 | compiled LoongArch object |
| mips64el-linux-muslabi64 | mips64r6+msa | compiled MIPS object |
| x86_64-windows-gnu | x86_64 | compiled Windows object |
| x86_64-linux-gnu | x86_64 | compiled Clang/Linux object |

Generated SVE assembly contains `whilelo`, predicated `ld1w` and
`fadd`; generated RVV assembly contains `vsetvli`, `vle32.v`,
`vfadd.vv` and `vadd.vv`. The real WASI SIMD128 regression executable
was linked and executed using Node's WASI runtime; it passed.

These results establish compiler compatibility and code generation for
these targets, not native execution on every physical ISA. ARM, RISC-V,
Power, IBM Z, MIPS and LoongArch hardware execution, MSVC-specific native
acceleration, and per-operation performance tuning remain unverified.
The C++20 portable path assumes 8-bit bytes and IEEE binary32/binary64.

Reproduce with:
```sh
make check
sh scripts/check_matrix.sh
ZIG=zig sh scripts/check_cross.sh
ZIG=zig NODE=node sh scripts/check_wasm.sh
```
