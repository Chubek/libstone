#pragma once
#include "simdette/core/convert.hpp"
#include <bit>
#include <cstdint>

namespace simdette {
// Explicit storage encodings. Arithmetic is performed in float32; no
// dependence on vendor half types, FP mode, or host endianness.
[[nodiscard]] constexpr std::uint16_t float_to_bfloat16(float f)noexcept{
    auto u=std::bit_cast<std::uint32_t>(f);
    if((u&0x7f800000u)==0x7f800000u && (u&0x007fffffu))
        return static_cast<std::uint16_t>((u>>16)|0x0040u);
    return static_cast<std::uint16_t>((u+0x7fffu+((u>>16)&1u))>>16);
}
[[nodiscard]] constexpr float bfloat16_to_float(std::uint16_t h)noexcept{
    return std::bit_cast<float>(std::uint32_t(h)<<16);
}
namespace detail {
constexpr std::uint32_t round_shift_even(std::uint32_t n,unsigned s)noexcept{
    if(!s)return n;
    if(s>=32)return 0;
    auto q=n>>s,r=n&((std::uint32_t(1)<<s)-1),half=std::uint32_t(1)<<(s-1);
    return q+(r>half||(r==half&&(q&1)));
}
}
[[nodiscard]] constexpr std::uint16_t float_to_half(float f)noexcept{
    auto u=std::bit_cast<std::uint32_t>(f);
    auto sign=std::uint16_t((u>>16)&0x8000u);
    unsigned e=(u>>23)&255u;std::uint32_t m=u&0x7fffffu;
    if(e==255)return static_cast<std::uint16_t>(sign|0x7c00u|(m?((m>>13)|0x0200u):0u));
    if(e==0)return sign;
    int he=static_cast<int>(e)-112;
    if(he>=31)return static_cast<std::uint16_t>(sign|0x7c00u);
    if(he<=0){
        if(he < -10)return sign;
        auto r=detail::round_shift_even(m|0x800000u,static_cast<unsigned>(14-he));
        return static_cast<std::uint16_t>(sign|r);
    }
    auto r=detail::round_shift_even(m,13);
    return static_cast<std::uint16_t>(sign|((static_cast<unsigned>(he)<<10)+r));
}
[[nodiscard]] constexpr float half_to_float(std::uint16_t h)noexcept{
    std::uint32_t sign=std::uint32_t(h&0x8000u)<<16,e=(h>>10)&31,m=h&1023u;
    if(e==31)return std::bit_cast<float>(sign|0x7f800000u|(m<<13));
    if(e==0){
        if(!m)return std::bit_cast<float>(sign);
        int ex=-14;while(!(m&1024u)){m<<=1;--ex;}
        return std::bit_cast<float>(sign|(std::uint32_t(ex+127)<<23)|((m&1023u)<<13));
    }
    return std::bit_cast<float>(sign|((e+112u)<<23)|(m<<13));
}
#define SIMD_FLOAT_CONVERSION(NAME,U,T) \
template<class A> [[nodiscard]] rebind_batch_t<U,T,A> NAME(batch<T,A> b)noexcept { \
    using R=rebind_batch_t<U,T,A>; typename R::array_type a{};auto src=b.array(); \
    for(std::size_t i=0;i<R::width;++i)a[i]=NAME(src[i]); \
    return R::from_array(a); \
}
SIMD_FLOAT_CONVERSION(float_to_half,std::uint16_t,float)
SIMD_FLOAT_CONVERSION(float_to_bfloat16,std::uint16_t,float)
SIMD_FLOAT_CONVERSION(half_to_float,float,std::uint16_t)
SIMD_FLOAT_CONVERSION(bfloat16_to_float,float,std::uint16_t)
#undef SIMD_FLOAT_CONVERSION
} // namespace simdette
