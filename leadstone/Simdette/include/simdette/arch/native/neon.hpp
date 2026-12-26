#pragma once
#include "simdette/arch/native/common.hpp"
#if defined(SIMDETTE_ARCH_NEON) && (defined(__aarch64__) || defined(_M_ARM64)) && !defined(SIMDETTE_FORCE_PORTABLE) && __has_include(<arm_neon.h>)
# include <arm_neon.h>
# include <array>
# include <cstring>
# define SIMDETTE_NATIVE_NEON64 1
namespace simdette::detail::native {
// All operations accept scalar pointers, load complete registers and finish
// with a bounded scalar tail. No alignment or accessible-padding assumption.
#define SIMD_NEON_BINARY_SMALL(T,S,N) \
template<binary_op Op> bool neon_binary(const T* a,const T* b,T* out,std::size_t n)noexcept { \
    if constexpr(Op==binary_op::div||Op==binary_op::rem)return false; \
    else {std::size_t i=0;for(;n-i>=N;i+=N){auto x=vld1q_##S(a+i),y=vld1q_##S(b+i);auto z=x; \
        if constexpr(Op==binary_op::add)z=vaddq_##S(x,y); \
        else if constexpr(Op==binary_op::sub)z=vsubq_##S(x,y); \
        else if constexpr(Op==binary_op::mul)z=vmulq_##S(x,y); \
        else if constexpr(Op==binary_op::bit_and)z=vandq_##S(x,y); \
        else if constexpr(Op==binary_op::bit_or)z=vorrq_##S(x,y); \
        else if constexpr(Op==binary_op::bit_xor)z=veorq_##S(x,y); \
        else if constexpr(Op==binary_op::min)z=vminq_##S(x,y); \
        else if constexpr(Op==binary_op::max)z=vmaxq_##S(x,y); \
        else if constexpr(Op==binary_op::sat_add)z=vqaddq_##S(x,y); \
        else if constexpr(Op==binary_op::sat_sub)z=vqsubq_##S(x,y); \
        vst1q_##S(out+i,z);} \
        for(;i<n;++i)out[i]=scalar_binary<Op>(a[i],b[i]);return true;} \
}
SIMD_NEON_BINARY_SMALL(std::int8_t,s8,16)
SIMD_NEON_BINARY_SMALL(std::uint8_t,u8,16)
SIMD_NEON_BINARY_SMALL(std::int16_t,s16,8)
SIMD_NEON_BINARY_SMALL(std::uint16_t,u16,8)
SIMD_NEON_BINARY_SMALL(std::int32_t,s32,4)
SIMD_NEON_BINARY_SMALL(std::uint32_t,u32,4)
#undef SIMD_NEON_BINARY_SMALL
#define SIMD_NEON_BINARY64(T,S) \
template<binary_op Op> bool neon_binary(const T* a,const T* b,T* out,std::size_t n)noexcept { \
    if constexpr(Op==binary_op::mul||Op==binary_op::div||Op==binary_op::rem)return false; \
    else {std::size_t i=0;for(;n-i>=2;i+=2){auto x=vld1q_##S(a+i),y=vld1q_##S(b+i);auto z=x; \
        if constexpr(Op==binary_op::add)z=vaddq_##S(x,y); \
        else if constexpr(Op==binary_op::sub)z=vsubq_##S(x,y); \
        else if constexpr(Op==binary_op::bit_and)z=vandq_##S(x,y); \
        else if constexpr(Op==binary_op::bit_or)z=vorrq_##S(x,y); \
        else if constexpr(Op==binary_op::bit_xor)z=veorq_##S(x,y); \
        else if constexpr(Op==binary_op::min)z=vbslq_##S(vcltq_##S(x,y),x,y); \
        else if constexpr(Op==binary_op::max)z=vbslq_##S(vcgtq_##S(x,y),x,y); \
        else if constexpr(Op==binary_op::sat_add)z=vqaddq_##S(x,y); \
        else if constexpr(Op==binary_op::sat_sub)z=vqsubq_##S(x,y); \
        vst1q_##S(out+i,z);} \
        for(;i<n;++i)out[i]=scalar_binary<Op>(a[i],b[i]);return true;} \
}
SIMD_NEON_BINARY64(std::int64_t,s64)
SIMD_NEON_BINARY64(std::uint64_t,u64)
#undef SIMD_NEON_BINARY64
#define SIMD_NEON_FP(T,S,N) \
template<binary_op Op> bool neon_binary(const T* a,const T* b,T* out,std::size_t n)noexcept { \
    if constexpr(!valid_binary<Op,T>||bit_op<T>(Op))return false; \
    else {std::size_t i=0;for(;n-i>=N;i+=N){auto x=vld1q_##S(a+i),y=vld1q_##S(b+i);auto z=x; \
        if constexpr(Op==binary_op::add)z=vaddq_##S(x,y); \
        else if constexpr(Op==binary_op::sub)z=vsubq_##S(x,y); \
        else if constexpr(Op==binary_op::mul)z=vmulq_##S(x,y); \
        else if constexpr(Op==binary_op::div)z=vdivq_##S(x,y); \
        else if constexpr(Op==binary_op::min)z=vbslq_##S(vcltq_##S(x,y),x,y); \
        else if constexpr(Op==binary_op::max)z=vbslq_##S(vcgtq_##S(x,y),x,y); \
        vst1q_##S(out+i,z);} \
        for(;i<n;++i)out[i]=scalar_binary<Op>(a[i],b[i]);return true;} \
} \
inline bool neon_fma(const T* a,const T* b,const T* c,T* out,std::size_t n)noexcept { \
    std::size_t i=0;for(;n-i>=N;i+=N)vst1q_##S(out+i,vfmaq_##S(vld1q_##S(c+i),vld1q_##S(a+i),vld1q_##S(b+i))); \
    for(;i<n;++i)out[i]=std::fma(a[i],b[i],c[i]);return true; \
}
SIMD_NEON_FP(float,f32,4)
SIMD_NEON_FP(double,f64,2)
#undef SIMD_NEON_FP
#define SIMD_NEON_CMP(T,S,U,US,N) \
template<compare_op Op> bool neon_compare(const T* a,const T* b,T* out,std::size_t n)noexcept { \
    std::size_t i=0;for(;n-i>=N;i+=N){auto x=vld1q_##S(a+i),y=vld1q_##S(b+i);auto m=vceqq_##S(x,y); \
        if constexpr(Op==compare_op::ne)m=veorq_##US(m,vdupq_n_##US(std::numeric_limits<U>::max())); \
        else if constexpr(Op==compare_op::lt)m=vcltq_##S(x,y); \
        else if constexpr(Op==compare_op::le)m=vcleq_##S(x,y); \
        else if constexpr(Op==compare_op::gt)m=vcgtq_##S(x,y); \
        else if constexpr(Op==compare_op::ge)m=vcgeq_##S(x,y); \
        std::array<U,N> tmp;vst1q_##US(tmp.data(),m);std::memcpy(out+i,tmp.data(),16);} \
    for(;i<n;++i)out[i]=truth<T>(scalar_compare<Op>(a[i],b[i]));return true; \
}
SIMD_NEON_CMP(std::int8_t,s8,std::uint8_t,u8,16)
SIMD_NEON_CMP(std::uint8_t,u8,std::uint8_t,u8,16)
SIMD_NEON_CMP(std::int16_t,s16,std::uint16_t,u16,8)
SIMD_NEON_CMP(std::uint16_t,u16,std::uint16_t,u16,8)
SIMD_NEON_CMP(std::int32_t,s32,std::uint32_t,u32,4)
SIMD_NEON_CMP(std::uint32_t,u32,std::uint32_t,u32,4)
SIMD_NEON_CMP(std::int64_t,s64,std::uint64_t,u64,2)
SIMD_NEON_CMP(std::uint64_t,u64,std::uint64_t,u64,2)
SIMD_NEON_CMP(float,f32,std::uint32_t,u32,4)
SIMD_NEON_CMP(double,f64,std::uint64_t,u64,2)
#undef SIMD_NEON_CMP
#define SIMD_NEON_SUM(T,S,N) \
inline bool neon_sum(const T* in,std::size_t n,T& out)noexcept{ \
    T r{};std::size_t i=0;for(;n-i>=N;i+=N)r=detail::add(r,vaddvq_##S(vld1q_##S(in+i))); \
    for(;i<n;++i)r=detail::add(r,in[i]);out=r;return true;}
SIMD_NEON_SUM(std::int8_t,s8,16)
SIMD_NEON_SUM(std::uint8_t,u8,16)
SIMD_NEON_SUM(std::int16_t,s16,8)
SIMD_NEON_SUM(std::uint16_t,u16,8)
SIMD_NEON_SUM(std::int32_t,s32,4)
SIMD_NEON_SUM(std::uint32_t,u32,4)
SIMD_NEON_SUM(std::int64_t,s64,2)
SIMD_NEON_SUM(std::uint64_t,u64,2)
SIMD_NEON_SUM(float,f32,4)
SIMD_NEON_SUM(double,f64,2)
#undef SIMD_NEON_SUM
inline std::size_t neon_bytes(const std::uint8_t* p,std::size_t n,std::uint8_t needle,bool count)noexcept {
    std::size_t i=0,total=0;auto key=vdupq_n_u8(needle);
    for(;n-i>=16;i+=16){
        auto m=vceqq_u8(vld1q_u8(p+i),key);
        if(count)total+=vaddvq_u8(vshrq_n_u8(m,7));
        else if(vmaxvq_u8(m)){std::array<std::uint8_t,16> x;vst1q_u8(x.data(),m);
            for(std::size_t j=0;j<16;++j)if(x[j])return i+j;}
    }
    for(;i<n;++i)if(p[i]==needle){if(!count)return i;++total;}
    return count?total:n;
}
} // namespace simdette::detail::native
#endif
