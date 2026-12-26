#pragma once
#include "simdette/data/bytes.hpp"
#include <bit>
#include <cstring>
#include <span>
#if defined(__linux__) && (defined(__aarch64__)||defined(__riscv))
# include <sys/auxv.h>
# include <sys/prctl.h>
#endif
#if defined(__aarch64__) && !defined(SIMDETTE_FORCE_SCALAR) && !defined(SIMDETTE_FORCE_PORTABLE)
# if defined(__linux__) && defined(__has_include) && (defined(__clang__) || (defined(__GNUC__) && __GNUC__>=11))
#  if __has_include(<arm_sve.h>)
#   include <arm_sve.h>
#   define SIMDETTE_SVE_MULTIVERSION 1
#  endif
#  if __has_include(<arm_acle.h>)
#   include <arm_acle.h>
#   define SIMDETTE_ARM_CRC_MULTIVERSION 1
#   define SIMDETTE_ARM_CRC32 1
#  endif
# endif
# if defined(__ARM_FEATURE_CRC32) && !defined(SIMDETTE_ARM_CRC32)
#  include <arm_acle.h>
#  define SIMDETTE_ARM_CRC32 1
# endif
#endif
// LLVM 19+ supports RV64 target("arch=+v") and exposes byte-vector intrinsics
// even in a baseline non-V translation unit. Other compiler versions use
// separately compiled RVV functions when vector ISA is enabled.
#if defined(__linux__) && defined(__riscv) && defined(__clang__) && __clang_major__>=19 && !defined(SIMDETTE_FORCE_SCALAR) && !defined(SIMDETTE_FORCE_PORTABLE)
# if __has_include(<riscv_vector.h>)
#  include <riscv_vector.h>
#  define SIMDETTE_RVV_MULTIVERSION 1
# endif
#endif
#if (defined(__i386__)||defined(__x86_64__)) && (defined(__GNUC__)||defined(__clang__)) && !defined(_MSC_VER) && !defined(SIMDETTE_FORCE_SCALAR) && !defined(SIMDETTE_FORCE_PORTABLE)
# include <immintrin.h>
# define SIMDETTE_X86_MULTIVERSION 1
#endif
namespace simdette::runtime {
enum class backend { automatic, scalar, sse2, avx2, avx512bw, compiled, neon, sve, rvv };
struct cpu_features {
    bool sse2=false, ssse3=false, sse41=false, sse42=false;
    bool avx=false,avx2=false,avx512f=false,avx512bw=false,avx512dq=false,avx512vl=false,fma=false;
    bool asimd=false, sve=false, sve2=false, rvv=false, arm_crc32=false;
    // True only when the runtime detector actually queried CPU/OS state.
    bool runtime_detected=false;
};
[[nodiscard]] inline cpu_features features()noexcept {
    cpu_features f;
#ifdef SIMDETTE_X86_MULTIVERSION
    __builtin_cpu_init();
    f.sse2=__builtin_cpu_supports("sse2"); f.ssse3=__builtin_cpu_supports("ssse3");
    f.sse41=__builtin_cpu_supports("sse4.1"); f.sse42=__builtin_cpu_supports("sse4.2");
    f.avx=__builtin_cpu_supports("avx"); f.avx2=__builtin_cpu_supports("avx2");
    f.avx512f=__builtin_cpu_supports("avx512f"); f.avx512bw=__builtin_cpu_supports("avx512bw");
    f.avx512dq=__builtin_cpu_supports("avx512dq"); f.avx512vl=__builtin_cpu_supports("avx512vl");
    f.fma=__builtin_cpu_supports("fma"); f.runtime_detected=true;
#endif
#if defined(__linux__) && defined(__aarch64__)
    // Linux AArch64 HWCAP ABI bits from asm/hwcap.h. Using the ABI numbers
    // also works in libc sysroots that do not ship the architecture headers.
    auto caps=getauxval(AT_HWCAP),caps2=getauxval(AT_HWCAP2);
    f.asimd=(caps&(1UL<<1))!=0; f.arm_crc32=(caps&(1UL<<7))!=0;
    f.sve=(caps&(1UL<<22))!=0; f.sve2=f.sve&&(caps2&(1UL<<1))!=0;
    f.runtime_detected=true;
#elif defined(__linux__) && defined(__riscv)
    f.rvv=(getauxval(AT_HWCAP)&(1UL<<('V'-'A')))!=0;
# if defined(PR_RISCV_V_GET_CONTROL) && defined(PR_RISCV_V_VSTATE_CTRL_CUR_MASK) && defined(PR_RISCV_V_VSTATE_CTRL_OFF)
    if(f.rvv){auto control=prctl(PR_RISCV_V_GET_CONTROL,0L,0L,0L,0L);
        if(control>=0 && (control&PR_RISCV_V_VSTATE_CTRL_CUR_MASK)==PR_RISCV_V_VSTATE_CTRL_OFF)f.rvv=false;}
# endif
    f.runtime_detected=true;
#elif defined(__aarch64__) || defined(_M_ARM64)
    // Non-Linux target contract: compiler-enabled ISA, no runtime query.
    f.asimd=build_neon;f.sve=build_sve;f.sve2=build_sve2;
# if defined(SIMDETTE_ARM_CRC32)
    f.arm_crc32=true;
# endif
#elif defined(__riscv)
    f.rvv=build_rvv;
#endif
    return f;
}
[[nodiscard]] inline bool available(backend b)noexcept{
    auto f=features();
    switch(b){
        case backend::automatic:case backend::scalar:return true;
        case backend::compiled:
            if constexpr(std::is_same_v<default_arch,simdette::neon>)return f.asimd;
            if constexpr(std::is_same_v<default_arch,simdette::sve>)return f.sve;
            if constexpr(std::is_same_v<default_arch,simdette::sve2>)return f.sve2;
            if constexpr(std::is_same_v<default_arch,simdette::rvv>)return f.rvv;
            return true;
        case backend::neon:return f.asimd&&simdette::detail::native::byte_kernel_available<simdette::neon>;
        case backend::sve:return f.sve&&(
#ifdef SIMDETTE_SVE_MULTIVERSION
            true ||
#endif
            simdette::detail::native::byte_kernel_available<simdette::sve>);
        case backend::rvv:return f.rvv&&(
#ifdef SIMDETTE_RVV_MULTIVERSION
            true ||
#endif
            simdette::detail::native::byte_kernel_available<simdette::rvv>);
        case backend::sse2:return f.sse2;
        case backend::avx2:return f.avx2;
        case backend::avx512bw:return f.avx512f&&f.avx512bw;
    }
    return false;
}
[[nodiscard]] inline backend choose(backend requested=backend::automatic)noexcept {
    if(requested!=backend::automatic)return available(requested)?requested:backend::scalar;
#ifdef SIMDETTE_X86_MULTIVERSION
    auto f=features();if(f.avx512f&&f.avx512bw)return backend::avx512bw;
    if(f.avx2)return backend::avx2;
    if(f.sse2)return backend::sse2;
#endif
    if(available(backend::sve))return backend::sve;
    if(available(backend::rvv))return backend::rvv;
    if(available(backend::neon))return backend::neon;
    return available(backend::compiled)?backend::compiled:backend::scalar;
}
// Compile-time tag dispatch for generic algorithms. Native GNU vector
// implementations are compiled only for the translation unit's enabled ISA.
// Unlike the multiversioned byte leaves, this API cannot make a globally
// -march=native binary safe on older machines.
template<class F> decltype(auto) dispatch_compiled(F&& f) {
#ifdef SIMDETTE_X86_MULTIVERSION
    auto cpu=features();
    if constexpr(build_avx512)if(cpu.avx512f)return f(avx512{});
    if constexpr(build_avx2)if(cpu.avx2)return f(avx2{});
    if constexpr(build_avx)if(cpu.avx)return f(avx{});
    if constexpr(build_sse)if(cpu.sse2)return f(sse{});
    return f(scalar{});
#elif defined(__aarch64__) || defined(_M_ARM64)
    auto cpu=features();
    if constexpr(build_sve2)if(cpu.sve2)return f(simdette::sve2{});
    if constexpr(build_sve)if(cpu.sve)return f(simdette::sve{});
    if constexpr(build_neon)if(cpu.asimd)return f(simdette::neon{});
    return f(scalar{});
#elif defined(__riscv)
    auto cpu=features();if constexpr(build_rvv)if(cpu.rvv)return f(simdette::rvv{});
    return f(scalar{});
#else
    return f(default_arch{});
#endif
}
namespace detail {
#ifdef SIMDETTE_X86_MULTIVERSION
// Each specialized leaf accepts only scalar ABI parameters. A baseline
// translation unit can call these only after CPU + OS support is established.
#define SIMD_TARGET(ISA) inline __attribute__((target(ISA),noinline))
SIMD_TARGET("sse2") std::size_t bytes_sse2(std::span<const data::byte> src,data::byte needle,bool count)noexcept{
    std::size_t i=0,total=0;auto key=_mm_set1_epi8(static_cast<char>(needle));
    for(;src.size()-i>=16;i+=16){auto x=_mm_loadu_si128(reinterpret_cast<const __m128i*>(src.data()+i));
        auto m=static_cast<std::uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi8(x,key)));
        if(count)total+=std::popcount(m);else if(m)return i+std::countr_zero(m);}
    for(;i<src.size();++i)if(src[i]==needle){if(!count)return i;++total;}
    return count?total:src.size();
}
SIMD_TARGET("avx2") std::size_t bytes_avx2(std::span<const data::byte> src,data::byte needle,bool count)noexcept{
    std::size_t i=0,total=0;auto key=_mm256_set1_epi8(static_cast<char>(needle));
    for(;src.size()-i>=32;i+=32){auto x=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(src.data()+i));
        auto m=static_cast<std::uint32_t>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(x,key)));
        if(count)total+=std::popcount(m);else if(m)return i+std::countr_zero(m);}
    for(;i<src.size();++i)if(src[i]==needle){if(!count)return i;++total;}
    return count?total:src.size();
}
// LLVM 19+ separates 512-bit EVEX from AVX-512 feature subsets.
#if defined(__clang__) && __clang_major__ >= 19
# define SIMD_AVX512_TARGET "avx512f,avx512bw,evex512"
#else
# define SIMD_AVX512_TARGET "avx512f,avx512bw"
#endif
SIMD_TARGET(SIMD_AVX512_TARGET) std::size_t bytes_avx512(std::span<const data::byte> src,data::byte needle,bool count)noexcept{
    std::size_t i=0,total=0;auto key=_mm512_set1_epi8(static_cast<char>(needle));
    for(;src.size()-i>=64;i+=64){auto x=_mm512_loadu_si512(src.data()+i);std::uint64_t m=_mm512_cmpeq_epi8_mask(x,key);
        if(count)total+=std::popcount(m);else if(m)return i+std::countr_zero(m);}
    for(;i<src.size();++i)if(src[i]==needle){if(!count)return i;++total;}
    return count?total:src.size();
}
SIMD_TARGET("sse4.2") std::uint32_t crc32c_x86(std::span<const data::byte> src,std::uint32_t seed)noexcept{
    std::uint32_t crc=~seed;std::size_t i=0;
#if defined(__x86_64__)
    for(;src.size()-i>=8;i+=8){std::uint64_t w;std::memcpy(&w,src.data()+i,8);crc=static_cast<std::uint32_t>(_mm_crc32_u64(crc,w));}
#endif
    for(;src.size()-i>=4;i+=4){std::uint32_t w;std::memcpy(&w,src.data()+i,4);crc=_mm_crc32_u32(crc,w);}
    for(;i<src.size();++i)crc=_mm_crc32_u8(crc,src[i]);
    return ~crc;
}
#undef SIMD_AVX512_TARGET
#undef SIMD_TARGET
#endif
// Target-attributed scalar-ABI leaves. On Linux ARM64 the baseline
// program can remain NEON-only; a separate SVE leaf runs only after HWCAP
// confirms SVE support. LLVM RV64 provides the analogous V leaf.
#if defined(SIMDETTE_SVE_MULTIVERSION)
# if defined(__clang__)
__attribute__((target("sve"),noinline))
# else
__attribute__((target("+sve"),noinline))
# endif
inline std::size_t bytes_sve_mv(std::span<const data::byte> src,data::byte needle,bool count)noexcept{
    std::size_t total=0;
    for(std::size_t i=0;i<src.size();){auto pg=svwhilelt_b8(std::uint64_t(0),std::uint64_t(src.size()-i));
        auto m=svcmpeq_n_u8(pg,svld1_u8(pg,src.data()+i),needle);
        if(count)total+=svcntp_b8(pg,m);
        else if(svptest_any(pg,m))return i+svcntp_b8(pg,svbrkb_b_z(pg,m));
        i+=std::min<std::size_t>(svcntb(),src.size()-i);
    }return count?total:src.size();
}
#endif
#if defined(SIMDETTE_RVV_MULTIVERSION)
__attribute__((target("arch=+v"),noinline))
inline std::size_t bytes_rvv_mv(std::span<const data::byte> src,data::byte needle,bool count)noexcept{
    std::size_t total=0;
    for(std::size_t i=0;i<src.size();){auto vl=__riscv_vsetvl_e8m1(src.size()-i);
        auto m=__riscv_vmseq_vx_u8m1_b8(__riscv_vle8_v_u8m1(src.data()+i,vl),needle,vl);
        if(count)total+=__riscv_vcpop_m_b8(m,vl);
        else{auto first=__riscv_vfirst_m_b8(m,vl);if(first>=0)return i+static_cast<std::size_t>(first);}
        i+=vl;
    }return count?total:src.size();
}
#endif
#if defined(SIMDETTE_ARM_CRC32)
# if defined(SIMDETTE_ARM_CRC_MULTIVERSION)
#  if defined(__clang__)
__attribute__((target("crc"),noinline))
#  else
__attribute__((target("+crc"),noinline))
#  endif
# endif
inline std::uint32_t crc32c_arm(std::span<const data::byte> src,std::uint32_t seed)noexcept {
    auto crc=~seed;std::size_t i=0;
    for(;src.size()-i>=8;i+=8){std::uint64_t w;std::memcpy(&w,src.data()+i,8);
        if constexpr(std::endian::native==std::endian::big)w=simdette::byteswap(w);
        crc=__crc32cd(crc,w);}
    for(;i<src.size();++i)crc=__crc32cb(crc,src[i]);
    return ~crc;
}
#endif
inline std::size_t byte_operation(std::span<const data::byte> src,data::byte needle,bool count,backend requested)noexcept{
    switch(choose(requested)){
#ifdef SIMDETTE_X86_MULTIVERSION
        case backend::sse2:return bytes_sse2(src,needle,count);
        case backend::avx2:return bytes_avx2(src,needle,count);
        case backend::avx512bw:return bytes_avx512(src,needle,count);
#endif
        case backend::neon:return simdette::detail::native::bytes<simdette::neon>(src.data(),src.size(),needle,count);
        case backend::sve:
#ifdef SIMDETTE_SVE_MULTIVERSION
            return bytes_sve_mv(src,needle,count);
#else
            return simdette::detail::native::bytes<simdette::sve>(src.data(),src.size(),needle,count);
#endif
        case backend::rvv:
#ifdef SIMDETTE_RVV_MULTIVERSION
            return bytes_rvv_mv(src,needle,count);
#else
            return simdette::detail::native::bytes<simdette::rvv>(src.data(),src.size(),needle,count);
#endif
        case backend::compiled:return count?data::count_byte(src,needle):data::find_byte(src,needle);
        default:return count?data::count_byte<scalar>(src,needle):data::find_byte<scalar>(src,needle);
    }
}
} // namespace detail
[[nodiscard]] inline std::size_t find_byte(std::span<const data::byte> src,data::byte needle,backend b=backend::automatic)noexcept{return detail::byte_operation(src,needle,false,b);}
[[nodiscard]] inline std::size_t count_byte(std::span<const data::byte> src,data::byte needle,backend b=backend::automatic)noexcept{return detail::byte_operation(src,needle,true,b);}
[[nodiscard]] inline std::uint32_t crc32c(std::span<const data::byte> src,std::uint32_t seed=0,bool allow_hardware=true)noexcept{
#ifdef SIMDETTE_X86_MULTIVERSION
    if(allow_hardware&&features().sse42)return detail::crc32c_x86(src,seed);
#elif defined(SIMDETTE_ARM_CRC32)
    if(allow_hardware&&features().arm_crc32)return detail::crc32c_arm(src,seed);
#else
    (void)allow_hardware;
#endif
    return data::crc32c(src,seed);
}
} // namespace simdette::runtime
