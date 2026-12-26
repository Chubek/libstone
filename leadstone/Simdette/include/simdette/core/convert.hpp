#pragma once
#include "simdette/core/batch.hpp"
#include <cmath>
#include <limits>
#include <utility>
#include <type_traits>

namespace simdette {
template<class U,class T,class A>
using rebind_batch_t=batch<U,std::conditional_t<sizeof(U)==sizeof(T)||std::is_same_v<A,scalar>,A,
        fixed_bytes<sizeof(U)*batch<T,A>::width>>>;

template<class U,class T> constexpr U saturating_cast(T x)noexcept {
    if constexpr(std::integral<U> && std::integral<T>) {
        if(std::in_range<U>(x))return static_cast<U>(x);
        if(std::cmp_less(x,0))return std::numeric_limits<U>::min();
        return std::numeric_limits<U>::max();
    } else if constexpr(std::integral<U> && std::floating_point<T>) {
        if(std::isnan(x))return 0;
        long double p=x;
        // Exact exclusive upper bound is 2^digits, even where long double
        // has the same precision as double. Avoid out-of-range conversion.
        const long double upper=std::ldexp(1.L,std::numeric_limits<U>::digits);
        const long double lower=std::signed_integral<U>?-upper:0.L;
        if(p>=upper)return std::numeric_limits<U>::max();
        if(p<=lower)return std::numeric_limits<U>::min();
        return static_cast<U>(p);
    } else {
        return static_cast<U>(x);
    }
}
template<class U,class T,class A>
[[nodiscard]] rebind_batch_t<U,T,A> convert(batch<T,A> b)noexcept {
    using R=rebind_batch_t<U,T,A>;
    typename R::array_type v{};auto in=b.array();
    for(std::size_t i=0;i<R::width;++i)v[i]=saturating_cast<U>(in[i]);
    return R::from_array(v);
}
template<class U,class T,class A> requires (batch<U,A>::bytes==batch<T,A>::bytes)
[[nodiscard]] batch<U,A> bitwise_cast(batch<T,A> b)noexcept {
    return batch<U,A>::from_native(b.value);
}
template<class U,class T,class A> requires(sizeof(U)==2*sizeof(T) && batch<T,A>::width>=2)
[[nodiscard]] auto widen_low(batch<T,A> b)noexcept {
    using R=batch<U,A>;typename R::array_type out{};auto src=b.array();
    for(std::size_t i=0;i<R::width;++i)out[i]=saturating_cast<U>(src[i]);
    return R::from_array(out);
}
template<class U,class T,class A> requires(sizeof(U)==2*sizeof(T) && batch<T,A>::width>=2)
[[nodiscard]] auto widen_high(batch<T,A> b)noexcept {
    using R=batch<U,A>;typename R::array_type out{};auto src=b.array();
    for(std::size_t i=0;i<R::width;++i)out[i]=saturating_cast<U>(src[i+R::width]);
    return R::from_array(out);
}
template<class U,class T,class A> requires(sizeof(T)==2*sizeof(U) && batch<U,A>::width==2*batch<T,A>::width)
[[nodiscard]] batch<U,A> narrow_saturate(batch<T,A> a,batch<T,A> b)noexcept {
    typename batch<U,A>::array_type out{};auto x=a.array(),y=b.array();
    for(std::size_t i=0;i<a.width;++i){out[i]=saturating_cast<U>(x[i]);out[i+a.width]=saturating_cast<U>(y[i]);}
    return batch<U,A>::from_array(out);
}
} // namespace simdette
