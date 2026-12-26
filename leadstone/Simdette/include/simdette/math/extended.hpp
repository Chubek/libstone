#pragma once
#include "simdette/core/mask.hpp"
#include <cmath>
#include <limits>
#include <utility>
namespace simdette {
#define SIMD_NAMED_OP(NAME,OP) \
template<class T,class A> [[nodiscard]] batch<T,A> NAME(batch<T,A> a,batch<T,A> b)noexcept{return a OP b;}
SIMD_NAMED_OP(add,+)
SIMD_NAMED_OP(sub,-)
SIMD_NAMED_OP(mul,*)
SIMD_NAMED_OP(div,/)
#undef SIMD_NAMED_OP
template<class T,class A> [[nodiscard]] batch<T,A> mul_add(batch<T,A> a,batch<T,A> b,batch<T,A> c)noexcept{return a*b+c;}
template<std::floating_point T,class A> [[nodiscard]] batch<T,A> fma(batch<T,A> a,batch<T,A> b,batch<T,A> c)noexcept{
    auto x=a.array(),y=b.array(),z=c.array();
    if constexpr(detail::native::available_type<T,A>){typename batch<T,A>::array_type out{};
        if(detail::native::fma<T,A>(x.data(),y.data(),z.data(),out.data(),a.width))return batch<T,A>::from_array(out);}
    for(std::size_t i=0;i<a.width;++i)x[i]=std::fma(x[i],y[i],z[i]);
    return batch<T,A>::from_array(x);
}
#define SIMD_FP_MAP(NAME,FN) \
template<std::floating_point T,class A> [[nodiscard]] batch<T,A> NAME(batch<T,A> b)noexcept{return b.map([](T x){return std::FN(x);});}
template<std::floating_point T,class A> [[nodiscard]] batch<T,A> reciprocal_sqrt(batch<T,A> b)noexcept{return b.map([](T x){return T(1)/std::sqrt(x);});}
SIMD_FP_MAP(expm1,expm1)
SIMD_FP_MAP(log1p,log1p)
SIMD_FP_MAP(cbrt,cbrt)
SIMD_FP_MAP(erf,erf)
SIMD_FP_MAP(erfc,erfc)
SIMD_FP_MAP(tgamma,tgamma)
SIMD_FP_MAP(lgamma,lgamma)
SIMD_FP_MAP(nearbyint,nearbyint)
#undef SIMD_FP_MAP
template<std::floating_point T,class A> [[nodiscard]] batch<T,A> reciprocal(batch<T,A> b)noexcept{return batch<T,A>(T(1))/b;}
template<std::floating_point T,class A> [[nodiscard]] std::pair<batch<T,A>,batch<T,A>> sincos(batch<T,A> b)noexcept{
    return {b.map([](T x){return std::sin(x);}),b.map([](T x){return std::cos(x);})};
}
#define SIMD_FP_BINARY(NAME,FN) \
template<std::floating_point T,class A> [[nodiscard]] batch<T,A> NAME(batch<T,A> a,batch<T,A> b)noexcept{return a.zip(b,[](T x,T y){return std::FN(x,y);});}
SIMD_FP_BINARY(hypot,hypot)
SIMD_FP_BINARY(copysign,copysign)
SIMD_FP_BINARY(fmin,fmin)
SIMD_FP_BINARY(fmax,fmax)
SIMD_FP_BINARY(fmod,fmod)
SIMD_FP_BINARY(remainder,remainder)
#undef SIMD_FP_BINARY
#define SIMD_FP_PRED(NAME,FN) \
template<std::floating_point T,class A> [[nodiscard]] batch_mask<T,A> NAME(batch<T,A> b)noexcept{std::array<bool,b.width> out{};auto a=b.array();for(std::size_t i=0;i<b.width;++i)out[i]=std::FN(a[i]);return batch_mask<T,A>::from_bools(out);}
SIMD_FP_PRED(isnan,isnan)
SIMD_FP_PRED(isinf,isinf)
SIMD_FP_PRED(isfinite,isfinite)
SIMD_FP_PRED(signbit,signbit)
SIMD_FP_PRED(isnormal,isnormal)
#undef SIMD_FP_PRED
template<std::floating_point T,class A> [[nodiscard]] batch_mask<T,A> is_nan(batch<T,A> b)noexcept{return isnan(b);}
template<std::floating_point T,class A> [[nodiscard]] batch_mask<T,A> is_inf(batch<T,A> b)noexcept{return isinf(b);}
} // namespace simdette
