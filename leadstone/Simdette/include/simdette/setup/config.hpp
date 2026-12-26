#pragma once

// Do not inject ISA flags into callers. A tag may be selected explicitly
// even when its native ISA is disabled; it then has portable storage.
#if defined(_MSC_VER)
# define SIMDETTE_ALWAYS_INLINE __forceinline
# define SIMDETTE_RESTRICT __restrict
#else
# define SIMDETTE_ALWAYS_INLINE __attribute__((always_inline))
# define SIMDETTE_RESTRICT __restrict__
#endif

#if !defined(SIMDETTE_FORCE_SCALAR)
# if defined(__AVX512F__)
#  define SIMDETTE_ARCH_AVX512 1
# endif
# if defined(__AVX2__)
#  define SIMDETTE_ARCH_AVX2 1
# endif
# if defined(__AVX__)
#  define SIMDETTE_ARCH_AVX 1
# endif
# if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#  define SIMDETTE_ARCH_SSE 1
# endif
# if defined(__ARM_FEATURE_SVE)
#  define SIMDETTE_ARCH_SVE 1
# endif
# if defined(__ARM_NEON) || defined(__ARM_NEON__) || defined(_M_ARM64)
#  define SIMDETTE_ARCH_NEON 1
# endif
# if defined(__wasm_simd128__)
#  define SIMDETTE_ARCH_WASM_SIMD128 1
# endif
# if defined(__riscv_vector)
#  define SIMDETTE_ARCH_RVV 1
# endif
# if defined(__VSX__)
#  define SIMDETTE_ARCH_VSX 1
# elif defined(__ALTIVEC__) || (defined(__VEC__) && !defined(__s390x__))
#  define SIMDETTE_ARCH_ALTIVEC 1
# endif
# if defined(__mips_msa)
#  define SIMDETTE_ARCH_MSA 1
# endif
# if defined(__loongarch_asx)
#  define SIMDETTE_ARCH_LASX 1
# endif
# if defined(__loongarch_sx)
#  define SIMDETTE_ARCH_LSX 1
# endif
# if defined(__s390x__) && defined(__VEC__)
#  define SIMDETTE_ARCH_ZVECTOR 1
# endif
#endif

#if (defined(__GNUC__) || defined(__clang__)) && !defined(_MSC_VER) && !defined(SIMDETTE_FORCE_PORTABLE) && !defined(SIMDETTE_FORCE_SCALAR)
# define SIMDETTE_COMPILER_VECTORS 1
#endif
