#pragma once
#include "simdette/core/batch.hpp"
#include <algorithm>
#include <array>
#include <utility>

namespace simdette {
template<class T,class A,class I> requires std::integral<I>
[[nodiscard]] batch<T,A> permute(batch<T,A> b,std::array<I,batch<T,A>::width> const& indices)noexcept {
    auto in=b.array();typename batch<T,A>::array_type out{};
    for(std::size_t i=0;i<b.width;++i)if(std::in_range<std::size_t>(indices[i])&&static_cast<std::size_t>(indices[i])<b.width)
        out[i]=in[static_cast<std::size_t>(indices[i])];
    return batch<T,A>::from_array(out);
}
template<std::size_t... I,class T,class A> requires(sizeof...(I)==batch<T,A>::width && ((I<batch<T,A>::width)&&...))
[[nodiscard]] batch<T,A> shuffle(batch<T,A> b)noexcept {
    auto a=b.array();return batch<T,A>::from_array({a[I]...});
}
template<class T,class A> [[nodiscard]] batch<T,A> reverse(batch<T,A> b)noexcept {
    auto a=b.array();std::reverse(a.begin(),a.end());return batch<T,A>::from_array(a);
}
template<class T,class A> [[nodiscard]] batch<T,A> rotate_lanes(batch<T,A> b,std::size_t n)noexcept{
    auto a=b.array();std::rotate(a.begin(),a.begin()+n%b.width,a.end());return batch<T,A>::from_array(a);
}
template<class T,class A> [[nodiscard]] batch<T,A> slide_left(batch<T,A> b,std::size_t n,T fill={})noexcept{
    auto a=b.array();typename batch<T,A>::array_type r{};r.fill(fill);
    if(n<b.width)for(std::size_t i=0;i<b.width-n;++i)r[i]=a[i+n];
    return batch<T,A>::from_array(r);
}
template<class T,class A> [[nodiscard]] batch<T,A> slide_right(batch<T,A> b,std::size_t n,T fill={})noexcept{
    auto a=b.array();typename batch<T,A>::array_type r{};r.fill(fill);
    if(n<b.width)for(std::size_t i=n;i<b.width;++i)r[i]=a[i-n];
    return batch<T,A>::from_array(r);
}
template<class T,class A> [[nodiscard]] std::pair<batch<T,A>,batch<T,A>> interleave(batch<T,A> a,batch<T,A> b)noexcept{
    auto x=a.array(),y=b.array();typename batch<T,A>::array_type lo{},hi{};
    for(std::size_t i=0;i<2*a.width;++i) {
        auto v=(i&1)?y[i/2]:x[i/2];
        if(i<a.width)lo[i]=v;else hi[i-a.width]=v;
    }
    return {batch<T,A>::from_array(lo),batch<T,A>::from_array(hi)};
}
template<class T,class A> [[nodiscard]] std::pair<batch<T,A>,batch<T,A>> deinterleave(batch<T,A> lo,batch<T,A> hi)noexcept {
    auto l=lo.array(),h=hi.array();typename batch<T,A>::array_type a{},b{};
    for(std::size_t i=0;i<2*lo.width;++i){auto v=i<lo.width?l[i]:h[i-lo.width];if(i&1)b[i/2]=v;else a[i/2]=v;}
    return {batch<T,A>::from_array(a),batch<T,A>::from_array(b)};
}
template<class T,class A> [[nodiscard]] batch<T,A> broadcast_lane(batch<T,A> b,std::size_t lane)noexcept {
    return batch<T,A>(lane<b.width?b[lane]:T{});
}
template<class T,class A=default_arch> [[nodiscard]] batch<T,A> iota(T first={},T step=T(1))noexcept {
    typename batch<T,A>::array_type out{};for(auto& x:out){x=first;first=detail::add(first,step);}
    return batch<T,A>::from_array(out);
}
} // namespace simdette
