# Simdette 0.2.1

**General-purpose, header-only C++20 SIMD abstraction.** Simdette provides
fixed-width typed vector objects, architecture traits, masks, data movement,
integer and floating-point operations, bulk algorithms, and small reusable
data, signal and image utilities. The original `batch<T, Arch>` template and
`vec*` / `mat*` linear-algebra API remain available.

## Start here

```cpp
#include <simdette/simdette.hpp>
#include <span>

using namespace simdette;
using V = batch<std::uint32_t>; // default_arch, selected by compiler target
auto a = iota<std::uint32_t>();
auto b = a * 2u + 1u;
auto m = greater(b, V(3));
auto c = compress(b, m);       // stable packing, active element count
```

```cpp
std::span<const std::uint8_t> bytes = /* caller-owned data */;
auto n = simdette::runtime::count_byte(bytes, '\n');
auto valid = simdette::data::validate_utf8(bytes);
```

Build with no dependencies beyond C++20:

```sh
c++ -std=c++20 -O2 -Iinclude main.cpp -o main
make check
```

Or install as `Simdette::simdette` with CMake:

```sh
cmake -S . -B build -DSIMDETTE_BUILD_TESTS=ON -DSIMDETTE_BUILD_DOCS=OFF
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /your/prefix
```

## Architecture model

| Family | Tags / implementation |
|---|---|
| x86 | SSE2, SSE3, SSSE3, SSE4.1/4.2, AVX, AVX2, AVX-512F/BW/DQ/VL; compiler-vector operations plus OS-aware multiversioned byte search/count and CRC32C |
| ARM | AArch64 NEON; native SVE/SVE2 predicated integer/FP kernels, indexed memory and range SDK |
| RISC-V | Native RVV m1 length-agnostic integer/FP operations, masks, compression, indexed memory and reductions |
| WebAssembly | SIMD128 compiler-vector backend |
| PowerPC | AltiVec / VSX compiler-vector backend |
| MIPS | MSA compiler-vector backend |
| LoongArch | LSX / LASX compiler-vector backend |
| IBM Z | Vector Facility compiler-vector backend |
| Other targets | Scalar or `fixed_bytes<N>` portable implementation |

Architecture tags are always usable. GCC/Clang use compiler vector types for
enabled fixed-width target ISAs; operations unsupported by an ISA are lowered
or use the portable lane implementation. Other compilers and explicitly
disabled architectures use ordinary C++ storage. This is not a claim that
every operation has a hand-written intrinsic on every architecture.

CMake exports **no forced ISA flags**. Choose `-march=native`, explicit target
flags, `SIMDETTE_FORCE_SCALAR`, or `SIMDETTE_FORCE_PORTABLE` intentionally.
A binary built globally with an advanced ISA is not necessarily runnable on
older hardware. See the [architecture manual](docs/manual/architecture-support.md).

## API families

- **Core:** all signed/unsigned fixed-width 8/16/32/64-bit integers, float and
  double; arithmetic, bit operations, comparisons, reductions, insertion,
  typed masks, bitsets, selection, shifts, rotations, saturating integer math.
- **Memory:** aligned allocator/vector/array; bounded partial/masked transfers,
  checked gather/scatter, compression and expansion.
- **Conversions and rearrangement:** bit-wise casts, lane-preserving numeric
  conversion, widening/narrowing, binary16/bfloat16, permute, interleave,
  slides, rotations and byte swapping.
- **Algorithms:** transform, binary transform, find/count/filter, prefix sums,
  reduction, mismatch and min/max; bounded tails and stable compaction.
- **Data processing:** byte classification, search, case conversion, UTF-8
  checking, hex/base64, CRC32C and endian conversion.
- **Numeric / signal / image:** FP classification and elementary functions,
  FMA, complex batches, FIR/dot product, RGBA deinterleave/composition/luma,
  Mandelbrot and original linear algebra.
- **Dispatch:** explicit architecture tags, runtime x86/Linux ARM64/RISC-V feature detection,
  generic dispatch among compiled tags, safe multiversioned byte leaves.

Read the [native AArch64/RVV guide](docs/manual/native-arm-rvv.md), the [API and contracts](docs/manual/general-simd.md), the
[architecture guide](docs/manual/architecture-support.md) and
[verification notes](docs/manual/verification.md).

License: MIT.
