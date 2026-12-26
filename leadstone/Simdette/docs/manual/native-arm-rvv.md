# Native AArch64 and RISC-V backends (0.2.1)

This is the follow-on to the Simdette 0.2 portable-core expansion. The
existing `batch<T,A>` remains a storable, fixed-width C++ value. AArch64
NEON uses 128-bit registers. SVE/SVE2 and RVV use native local, sizeless
registers rather than illegal sizeless data members; their batch facade
retains a fixed 128-bit logical tile. The length-agnostic span SDK uses
the actual hardware vector length.

## Supported native operations

| Operation | AArch64 NEON | AArch64 SVE / SVE2 | RISC-V RVV m1 |
|---|---|---|---|
| Integer add/subtract | i/u8/16/32/64 | i/u8/16/32/64 | i/u8/16/32/64, gated by ELEN |
| Integer multiply | i/u8/16/32 (64-bit fallback) | i/u8/16/32/64 | i/u8/16/32/64, gated by ELEN |
| Integer division | portable | predicated i/u32/64; narrow fallback | i/u8/16/32/64 |
| Integer remainder | portable | portable | i/u8/16/32/64 |
| Integer AND/OR/XOR, min/max, sat add/sub | all integer lane types | all integer lane types | all enabled integer lane types |
| FP add/sub/mul/div, min/max | f32/f64 | f32/f64 | f32/f64 gated by vector FP ELEN |
| Six comparisons | native all supported lane types | native all supported lane types | native all supported lane types |
| Fused multiply-add | f32/f64 VFMA | f32/f64 FMLA | f32/f64 VFMACC |
| Fast sum | native horizontal reduction | native predicated reduction | native vector reduction |
| Byte search/count | compare + horizontal reduction | predicate count/first-match | VFIRST/VCPOP |
| Stable equality compaction | portable | COMPACT 32/64-bit elements | VCOMPRESS for enabled lane types |
| Checked indexed gather | portable | u32/u64 element indices, 32/64-bit values | masked indexed loads with checked byte-offset scaling |
| Checked indexed scatter | portable | native with unique-index promise; ordered fallback | ordered masked indexed stores, duplicates last-win |
| FP bitwise, saturation multiply, complex shuffles | compiler-vector / portable | portable tile fallback | portable tile fallback |

The fixed batch operators use the corresponding native leaves, including
saturation, comparisons, min/max and FMA. Unsupported instructions retain
the prior documented scalar semantics. Floating bitwise operations remain
available over the raw lane representation. `native_range_available<T,A>`
and `native_binary_available<Op,T,A>` expose compiled implementation
availability, not proof of runtime CPU support.

All integer arithmetic retains Simdette's modular semantics; quotient and
remainder by zero are zero (RVV native zero-divisor results are explicitly
corrected). Signed min/-1 is defined. AArch64 and RISC-V native saturating
instructions may affect architectural sticky saturation flags. Floating-point
min/max use comparisons and selection, preserving the existing choice of
the second operand on equality or unordered comparisons rather than changing
NaN/signed-zero behavior to hardware FMIN/FMAX semantics. `scalable_sum_fast`
permits FP reassociation; use `sum` for sequential order.

## Native range SDK

```cpp
#include <simdette/simdette.hpp>
using namespace simdette;

bool add_vectors(std::span<const float> a, std::span<const float> b,
                 std::span<float> out) {
    return scalable_add<float>(a, b, out);
}
```

All range binary operations use
`scalable_binary<binary_op::add,T,A>(a,b,out)`, with named wrappers
`scalable_add/sub/mul/div/rem/bit_and/bit_or/bit_xor/min/max/sat_add/sat_sub`.
Choose an explicit architecture tag or the default. Inputs and outputs must
match sizes; size errors return false before writes. Exact in-place aliasing
is permitted, partial overlap is not.

`scalable_compare<compare_op::lt,T,A>(a,b,masks)` writes canonical all-bits
masks, not numeric 1. `scalable_fma<T,A>` performs fused arithmetic;
`scalable_sum_fast<T,A>` reduces; `scalable_filter_equal<T,A>` returns
both total matches and actual writes, and supports exact in-place compaction.
SVE uses whilelt predicates, RVV honors the VL returned by each vsetvl;
NEON handles a complete register then a scalar tail. None read past spans.

### Indexed memory

```cpp
std::array<float, 3> input{2.f, 4.f, 8.f};
std::array<std::uint32_t, 4> indices{2, 0, 999, 1};
std::array<float, 4> output{};
std::array<std::uint32_t, 4> valid{};
auto status = gather_indexed<float, std::uint32_t>(
    input, indices, output, -1.0f, valid);
```

Output is [8,2,-1,4], with three valid lanes. The optional validity span
contains all-bits-set for valid lanes. Size mismatch returns false without
writes. Negative/overflowed and out-of-bounds indices are invalid.
RVV indexed instructions take *byte* offsets: the native backend rejects
domains whose valid scaled index cannot fit the index element type, before
any write, so the scalar fallback can preserve correctness.

`scatter_indexed` defaults to ordered last-valid-lane-wins for duplicate
indices. RVV uses the ordered indexed-store instruction; SVE uses native
scatter only if `scatter_policy::unique_indices` is explicitly supplied,
a caller promise that valid indices are distinct. Otherwise SVE takes the
ordered reference implementation. The bounds check is always retained;
invalid destinations are ignored. Input and output spans must not overlap.

## Feature detection and baseline multiversioning

Linux AArch64 reads HWCAP ASIMD, SVE and CRC32 and HWCAP2 SVE2. Linux
RISC-V reads the V HWCAP bit and checks PR_RISCV_V_GET_CONTROL where
the kernel interface is available. The feature data distinguishes queried
OS information from a compile-target assumption.

For Linux AArch64, target-attributed SVE byte search/count and CRC32C
leaves can be compiled into a NEON baseline executable (Clang or sufficiently
recent GCC). The call is selected only when the corresponding HWCAP is
available. LLVM 19+ likewise supports a target("arch=+v") RVV byte leaf in
a baseline RV64 non-V executable. The portable and compilation-target
fallbacks remain. General native arithmetic/indexed range functions require
their compilation-target ISA; generic C++ callbacks cannot be transparently
multiversioned. Do not globally compile a binary with SVE/RVV and then expect
it to run on a non-vector CPU merely because one dispatcher checks HWCAP.

Use `SIMDETTE_FORCE_SCALAR` or `SIMDETTE_FORCE_PORTABLE` to disable the native
paths. On other compilers/OSes, disabled or unsupported features retain
portable semantics; no unverified target attributes are emitted.

## Verification

Run the host suites with `make check`; use the official Zig compiler and
QEMU user-mode executables for the reproducible target matrix:

```sh
ZIG=zig QEMU_AARCH64=qemu-aarch64 QEMU_RISCV64=qemu-riscv64 \
    sh scripts/check_arm_rvv.sh
```

QEMU does not require sudo or binfmt registration for this script.
See [native verification results](native-arm-rvv-verification.md).
