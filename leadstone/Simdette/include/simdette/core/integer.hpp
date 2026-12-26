#pragma once
#include "simdette/core/batch.hpp"
#include <bit>
#include <utility>

namespace simdette {
#define SIMD_SAT(NAME) \
template<std::integral T,class A> [[nodiscard]] batch<T,A> NAME(batch<T,A> a,batch<T,A> b)noexcept { \
    if constexpr(binary_op::NAME==binary_op::sat_add||binary_op::NAME==binary_op::sat_sub) { \
        if constexpr(detail::native::available_type<T,A>){auto x=a.array(),y=b.array();typename batch<T,A>::array_type out{}; \
            if(detail::native::binary<binary_op::NAME,T,A>(x.data(),y.data(),out.data(),a.width))return batch<T,A>::from_array(out);} \
    }return a.zip(b,detail::NAME<T>); }
SIMD_SAT(sat_add)
SIMD_SAT(sat_sub)
template<std::integral T,class A> [[nodiscard]] batch<T,A> sat_mul(batch<T,A> a,batch<T,A> b)noexcept{return a.zip(b,detail::sat_mul<T>);}
#undef SIMD_SAT
template<std::integral T,class A> [[nodiscard]] batch<T,A> logical_shift_right(batch<T,A> b,unsigned n)noexcept{return b.map([n](T v){return detail::shift_logical(v,n);});}
template<std::integral T,class A,std::integral I,class IA> requires(batch<T,A>::width==batch<I,IA>::width)
[[nodiscard]] batch<T,A> variable_shift_left(batch<T,A> b,batch<I,IA> counts)noexcept{
    auto a=b.array();auto c=counts.array();
    for(std::size_t i=0;i<b.width;++i)a[i]=detail::shift_left(a[i],std::in_range<unsigned>(c[i])?static_cast<unsigned>(c[i]):unsigned(sizeof(T)*8));
    return batch<T,A>::from_array(a);
}
template<std::integral T,class A,std::integral I,class IA> requires(batch<T,A>::width==batch<I,IA>::width)
[[nodiscard]] batch<T,A> variable_shift_right(batch<T,A> b,batch<I,IA> counts)noexcept{
    auto a=b.array();auto c=counts.array();
    for(std::size_t i=0;i<b.width;++i)a[i]=detail::shift_right(a[i],std::in_range<unsigned>(c[i])?static_cast<unsigned>(c[i]):unsigned(sizeof(T)*8));
    return batch<T,A>::from_array(a);
}
template<std::integral T,class A> [[nodiscard]] batch<T,A> rotl(batch<T,A> b,int n)noexcept{
    return b.map([n](T v){return detail::from_bits<T>(std::rotl(detail::bits(v),n));});
}
template<std::integral T,class A> [[nodiscard]] batch<T,A> rotr(batch<T,A> b,int n)noexcept{
    return b.map([n](T v){return detail::from_bits<T>(std::rotr(detail::bits(v),n));});
}
#define SIMD_COUNT(NAME) \
template<std::integral T,class A> [[nodiscard]] batch<T,A> NAME(batch<T,A> b)noexcept{return b.map([](T v){return static_cast<T>(std::NAME(detail::bits(v)));});}
SIMD_COUNT(popcount)
SIMD_COUNT(countl_zero)
SIMD_COUNT(countr_zero)
SIMD_COUNT(countl_one)
SIMD_COUNT(countr_one)
#undef SIMD_COUNT
template<std::integral T> constexpr T byteswap(T v)noexcept {
    using U=detail::lane_bits_t<T>;U from=detail::bits(v),to=0;
    for(std::size_t i=0;i<sizeof(T);++i){to=static_cast<U>((std::uint64_t(to)<<8)|(from&U(255)));from=static_cast<U>(from>>8);}
    return detail::from_bits<T>(to);
}
template<std::integral T,class A> [[nodiscard]] batch<T,A> byteswap(batch<T,A> b)noexcept{return b.map([](T v){return byteswap(v);});}
template<std::integral T,class A> [[nodiscard]] batch<T,A> bit_reverse(batch<T,A> b)noexcept{
    return b.map([](T v){using U=detail::lane_bits_t<T>;U from=detail::bits(v),to=0;for(unsigned i=0;i<sizeof(T)*8;++i){to=static_cast<U>((std::uint64_t(to)<<1)|(from&1));from=static_cast<U>(from>>1);}return detail::from_bits<T>(to);});
}
} // namespace simdette
