# Architecture support and portability

All tags live in `simdette/setup/detect_arch.hpp`. The user chooses
`batch<T, A>`; the default is chosen at compile time. No architecture flags
are added by the library.

| Tags | Logical width (bytes) | When compiler vector storage is enabled |
|---|---:|---|
| scalar | sizeof(T) | never |
| sse / sse2, sse3, ssse3, sse41, sse42 | 16 | corresponding compiler target flag |
| avx, avx2 | 32 | AVX / AVX2 |
| avx512 / avx512f, avx512bw, avx512dq, avx512vl | 64 | corresponding AVX-512 subset |
| neon | 16 | ARM NEON |
| sve, sve2 | 16 | fixed logical tile powered by local SVE registers; scalable range API separate |
| simd128 | 16 | WebAssembly SIMD128 |
| rvv | 16 | fixed logical tile powered by local RVV registers; scalable range API separate |
| altivec, vsx | 16 | PowerPC AltiVec/VSX |
| msa | 16 | MIPS MSA |
| lsx, lasx | 16 / 32 | LoongArch LSX/LASX |
| zvector | 16 | IBM Z Vector Facility |
| fixed_bytes<N> | N (at least one lane) | portable array; N power of two, <=4096 |

`architecture_traits<A>::compiled` reports compiler target features, not
runtime availability. `batch<T,A>::compiler_vector` reports use of a
compiler-vector storage type. Neither means every operation is emitted as a
single hardware instruction. For example AVX-only integer multiply may require
multiple instructions; division, transcendental functions, general
permutations and checked indexed memory use portable lane routines where
necessary. MSVC and other compilers can use the portable array implementation
without GNU vector extensions. The compiler may auto-vectorize that code.

`portable128`, `portable256`, and `portable512` are always valid aliases
to fixed byte tiles. The explicit scalar tag is a one-element oracle.
Unsupported architecture tags retain their logical widths and have no
unavailable instructions. `SIMDETTE_FORCE_SCALAR` selects scalar default
and disables compiler-vector types and multiversioned runtime leaves.
`SIMDETTE_FORCE_PORTABLE` keeps the default target width but disables those
explicit acceleration paths.

For scalable machines, `batch<T,sve>` and `batch<T,rvv>` retain fixed
128-bit objects, since C++ sizeless register types cannot be data members.
`native_vector_bytes<A>()` / `native_lanes<T,A>()` query the actual SVE or
RVV VLEN when intrinsics are available. The `for_each_scalable_chunk` helper
passes bounded spans. The native range SDK now includes arithmetic, logical
operations, saturation, comparisons, reductions, FMA, compaction, byte
search, and checked indexed memory for the supported types and operations.
Fixed `batch` objects call the same native leaves when appropriate; they
remain storable C++ objects. See [native ARM/RVV](native-arm-rvv.md) for the
precise instruction and fallback matrix. Unsupported targets do not lie
about actual scalable hardware width.

## Runtime selection

`runtime::features()` queries x86 CPU and operating-system feature support
using the compiler's CPU detection. Linux AArch64 and RISC-V query
OS HWCAP/HWCAP2; RISC-V checks per-thread vector-disable state when the
system headers expose the Linux interface. For byte search/count and CRC32C,
runtime functions use separately target-attributed x86 and AArch64 leaves
and Clang 19+ RV64 V byte leaves. They call these only after checking support,
with scalar or compile-target fallbacks. A request for an unavailable explicit backend falls back to scalar.

`runtime::dispatch_compiled([](auto arch){ ... })` dispatches among tags
available in the compilation target. It is not generic multiversioning:
the callback can instantiate any of the compiled tags (same return type).
Non-x86 uses the compiler's default tag. To distribute a truly baseline-safe
binary, compile callers with baseline flags or compile target-specific
translation units behind a scalar ABI. Never share layout-dependent
`batch<T,A>` ABI across translation units with different target/config macros.
The public `value` member is a native compiler register when supported,
otherwise a portable array, or T itself on scalar. Use `from_native<R>` /
`as_native<R>` for same-sized register interoperability and `array()` for
a stable portable lane representation. Raw register layouts and cross-version
binary ABI are not promised.

## Extending architectures

Specialize `architecture_traits<YourTag>` for a supported power-of-two
logical register size, name, feature flag and scalable flag. The primary
batch template automatically supplies lane-correct portable behavior.
An architecture with a native scalable ISA should expose range-based
specializations rather than storing sizeless registers as class fields.
External code can use its own algorithms over the public typed batch and mask
contracts, without modifying linear algebra.

See [verification](verification.md) for what was compiled and executed.
