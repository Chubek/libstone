#pragma once
#include "simdette/setup/config.hpp"
#include <cstddef>
#include <string_view>

namespace simdette {
struct scalar {};
struct sse {}; using sse2 = sse;
struct sse3 {}; struct ssse3 {}; struct sse41 {}; struct sse42 {};
struct avx {}; struct avx2 {}; struct avx512 {}; using avx512f = avx512;
struct avx512bw {}; struct avx512dq {}; struct avx512vl {};
struct neon {}; struct sve {}; struct sve2 {};
struct simd128 {}; struct rvv {}; struct altivec {}; struct vsx {};
struct msa {}; struct lsx {}; struct lasx {}; struct zvector {};
template <std::size_t Bytes> struct fixed_bytes {
    static_assert(Bytes > 0 && Bytes <= 4096 && (Bytes & (Bytes-1)) == 0,
                  "fixed_bytes must be a power of two, <=4096");
};
using portable128 = fixed_bytes<16>;
using portable256 = fixed_bytes<32>;
using portable512 = fixed_bytes<64>;

// Register widths are logical object widths. Scalable ISAs deliberately use
// a 128-bit fixed tile; their true VLEN is queried by scalable.hpp.
template<class Arch> struct architecture_traits;
#define SIMDETTE_TRAITS(A, B, SC, FLAG) \
template<> struct architecture_traits<A> { \
    static constexpr std::string_view name = #A; \
    static constexpr std::size_t bytes = B; \
    static constexpr bool scalable = SC; \
    static constexpr bool compiled = FLAG; \
}
SIMDETTE_TRAITS(scalar,0,false,true);
#if defined(SIMDETTE_ARCH_SSE)
inline constexpr bool build_sse=true;
#else
inline constexpr bool build_sse=false;
#endif
#if defined(__SSE3__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_sse3=true;
#else
inline constexpr bool build_sse3=false;
#endif
#if defined(__SSSE3__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_ssse3=true;
#else
inline constexpr bool build_ssse3=false;
#endif
#if defined(__SSE4_1__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_sse41=true;
#else
inline constexpr bool build_sse41=false;
#endif
#if defined(__SSE4_2__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_sse42=true;
#else
inline constexpr bool build_sse42=false;
#endif
#if defined(SIMDETTE_ARCH_AVX)
inline constexpr bool build_avx=true;
#else
inline constexpr bool build_avx=false;
#endif
#if defined(SIMDETTE_ARCH_AVX2)
inline constexpr bool build_avx2=true;
#else
inline constexpr bool build_avx2=false;
#endif
#if defined(SIMDETTE_ARCH_AVX512)
inline constexpr bool build_avx512=true;
#else
inline constexpr bool build_avx512=false;
#endif
#if defined(__AVX512BW__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_avx512bw=true;
#else
inline constexpr bool build_avx512bw=false;
#endif
#if defined(__AVX512DQ__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_avx512dq=true;
#else
inline constexpr bool build_avx512dq=false;
#endif
#if defined(__AVX512VL__) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_avx512vl=true;
#else
inline constexpr bool build_avx512vl=false;
#endif
#if defined(SIMDETTE_ARCH_NEON)
inline constexpr bool build_neon=true;
#else
inline constexpr bool build_neon=false;
#endif
#if defined(SIMDETTE_ARCH_SVE)
inline constexpr bool build_sve=true;
#else
inline constexpr bool build_sve=false;
#endif
#if defined(__ARM_FEATURE_SVE2) && !defined(SIMDETTE_FORCE_SCALAR)
inline constexpr bool build_sve2=true;
#else
inline constexpr bool build_sve2=false;
#endif
#if defined(SIMDETTE_ARCH_WASM_SIMD128)
inline constexpr bool build_wasm=true;
#else
inline constexpr bool build_wasm=false;
#endif
#if defined(SIMDETTE_ARCH_RVV)
inline constexpr bool build_rvv=true;
#else
inline constexpr bool build_rvv=false;
#endif
#if defined(SIMDETTE_ARCH_VSX)
inline constexpr bool build_vsx=true, build_altivec=true;
#elif defined(SIMDETTE_ARCH_ALTIVEC)
inline constexpr bool build_vsx=false, build_altivec=true;
#else
inline constexpr bool build_vsx=false, build_altivec=false;
#endif
#if defined(SIMDETTE_ARCH_MSA)
inline constexpr bool build_msa=true;
#else
inline constexpr bool build_msa=false;
#endif
#if defined(SIMDETTE_ARCH_LSX)
inline constexpr bool build_lsx=true;
#else
inline constexpr bool build_lsx=false;
#endif
#if defined(SIMDETTE_ARCH_LASX)
inline constexpr bool build_lasx=true;
#else
inline constexpr bool build_lasx=false;
#endif
#if defined(SIMDETTE_ARCH_ZVECTOR)
inline constexpr bool build_zvector=true;
#else
inline constexpr bool build_zvector=false;
#endif
SIMDETTE_TRAITS(sse,16,false,build_sse);
SIMDETTE_TRAITS(sse3,16,false,build_sse3);
SIMDETTE_TRAITS(ssse3,16,false,build_ssse3);
SIMDETTE_TRAITS(sse41,16,false,build_sse41);
SIMDETTE_TRAITS(sse42,16,false,build_sse42);
SIMDETTE_TRAITS(avx,32,false,build_avx);
SIMDETTE_TRAITS(avx2,32,false,build_avx2);
SIMDETTE_TRAITS(avx512,64,false,build_avx512);
SIMDETTE_TRAITS(avx512bw,64,false,build_avx512bw);
SIMDETTE_TRAITS(avx512dq,64,false,build_avx512dq);
SIMDETTE_TRAITS(avx512vl,64,false,build_avx512vl);
SIMDETTE_TRAITS(neon,16,false,build_neon);
SIMDETTE_TRAITS(sve,16,true,build_sve);
SIMDETTE_TRAITS(sve2,16,true,build_sve2);
SIMDETTE_TRAITS(simd128,16,false,build_wasm);
SIMDETTE_TRAITS(rvv,16,true,build_rvv);
SIMDETTE_TRAITS(altivec,16,false,build_altivec);
SIMDETTE_TRAITS(vsx,16,false,build_vsx);
SIMDETTE_TRAITS(msa,16,false,build_msa);
SIMDETTE_TRAITS(lsx,16,false,build_lsx);
SIMDETTE_TRAITS(lasx,32,false,build_lasx);
SIMDETTE_TRAITS(zvector,16,false,build_zvector);
#undef SIMDETTE_TRAITS
template<std::size_t B> struct architecture_traits<fixed_bytes<B>> {
    static constexpr std::string_view name="fixed_bytes";
    static constexpr std::size_t bytes=B;
    static constexpr bool scalable=false, compiled=false;
};
#if defined(SIMDETTE_ARCH_AVX512)
using default_arch=avx512;
#elif defined(SIMDETTE_ARCH_AVX2)
using default_arch=avx2;
#elif defined(SIMDETTE_ARCH_AVX)
using default_arch=avx;
#elif defined(SIMDETTE_ARCH_SSE)
using default_arch=sse;
#elif defined(SIMDETTE_ARCH_SVE) && defined(__ARM_FEATURE_SVE2)
using default_arch=sve2;
#elif defined(SIMDETTE_ARCH_SVE)
using default_arch=sve;
#elif defined(SIMDETTE_ARCH_NEON)
using default_arch=neon;
#elif defined(SIMDETTE_ARCH_WASM_SIMD128)
using default_arch=simd128;
#elif defined(SIMDETTE_ARCH_RVV)
using default_arch=rvv;
#elif defined(SIMDETTE_ARCH_ZVECTOR)
using default_arch=zvector;
#elif defined(SIMDETTE_ARCH_VSX)
using default_arch=vsx;
#elif defined(SIMDETTE_ARCH_ALTIVEC)
using default_arch=altivec;
#elif defined(SIMDETTE_ARCH_MSA)
using default_arch=msa;
#elif defined(SIMDETTE_ARCH_LASX)
using default_arch=lasx;
#elif defined(SIMDETTE_ARCH_LSX)
using default_arch=lsx;
#else
using default_arch=scalar;
#endif
} // namespace simdette
