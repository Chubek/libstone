#pragma once
#include "simdette/core/mask.hpp"
#include <span>
#include <utility>
#include <algorithm>
#include <cstring>

namespace simdette {
// Bounded API: inactive lanes are never dereferenced, even if they would
// cross a page boundary. An empty span can use nullptr.
template<class T,class A=default_arch> [[nodiscard]] batch<T,A> load_partial(std::span<const T> src,T fill={})noexcept{
    using B=batch<T,A>;if(src.size()>=B::width)return B::load_unaligned(src.data());
    typename B::array_type a{};a.fill(fill);
    if(!src.empty())std::memcpy(a.data(),src.data(),src.size_bytes());
    return B::from_array(a);
}
template<class T,class A> std::size_t store_partial(std::span<T> dst,batch<T,A> b)noexcept{
    auto n=std::min(dst.size(),b.width);if(n==b.width)b.store_unaligned(dst.data());
    else if(n){auto a=b.array();std::memcpy(dst.data(),a.data(),n*sizeof(T));}
    return n;
}
template<class T,class A> [[nodiscard]] batch<T,A> load_masked(std::span<const T> src,batch_mask<T,A> m,T fill={})noexcept{
    typename batch<T,A>::array_type a{};a.fill(fill);
    for(std::size_t i=0;i<std::min(src.size(),m.width);++i)if(m[i])a[i]=src[i];
    return batch<T,A>::from_array(a);
}
template<class T,class A> std::size_t store_masked(std::span<T> dst,batch_mask<T,A> m,batch<T,A> b)noexcept{
    auto a=b.array();std::size_t n=0;
    for(std::size_t i=0;i<std::min(dst.size(),b.width);++i)if(m[i]){dst[i]=a[i];++n;}
    return n;
}
template<class T,class A> struct gather_result {batch<T,A> values;batch_mask<T,A> valid;};
template<class T,class A=default_arch,std::integral I,class IA> requires(batch<T,A>::width==batch<I,IA>::width)
[[nodiscard]] gather_result<T,A> gather(std::span<const T> src,batch<I,IA> indices,batch_mask<T,A> requested=batch_mask<T,A>(true),T fill={})noexcept{
    using B=batch<T,A>;typename B::array_type out{};out.fill(fill);std::array<bool,B::width> valid{};
    auto ix=indices.array();
    for(std::size_t i=0;i<B::width;++i)if(requested[i]&&std::in_range<std::size_t>(ix[i])){
        auto j=static_cast<std::size_t>(ix[i]);if(j<src.size()){out[i]=src[j];valid[i]=true;}
    }
    return {B::from_array(out),batch_mask<T,A>::from_bools(valid)};
}
// Duplicate indexes are resolved in lane order (last enabled lane wins).
template<class T,class A,std::integral I,class IA> requires(batch<T,A>::width==batch<I,IA>::width)
[[nodiscard]] batch_mask<T,A> scatter(std::span<T> dst,batch<I,IA> indices,batch<T,A> b,batch_mask<T,A> requested=batch_mask<T,A>(true))noexcept{
    std::array<bool,b.width> valid{};auto ix=indices.array();auto a=b.array();
    for(std::size_t i=0;i<b.width;++i)if(requested[i]&&std::in_range<std::size_t>(ix[i])){
        auto j=static_cast<std::size_t>(ix[i]);if(j<dst.size()){dst[j]=a[i];valid[i]=true;}
    }
    return batch_mask<T,A>::from_bools(valid);
}
template<class T,class A> struct compress_result {batch<T,A> values;std::size_t count;};
template<class T,class A> [[nodiscard]] compress_result<T,A> compress(batch<T,A> b,batch_mask<T,A> mask,T fill={})noexcept{
    typename batch<T,A>::array_type a{},in=b.array();a.fill(fill);std::size_t n=0;
    for(std::size_t i=0;i<b.width;++i)if(mask[i])a[n++]=in[i];
    return {batch<T,A>::from_array(a),n};
}
struct compact_store_result {std::size_t written, matched;};
template<class T,class A> [[nodiscard]] compact_store_result compress_store(std::span<T> dst,batch<T,A> b,batch_mask<T,A> m)noexcept{
    auto c=compress(b,m);auto n=std::min(c.count,dst.size());
    auto a=c.values.array();if(n)std::memcpy(dst.data(),a.data(),n*sizeof(T));return {n,c.count};
}
template<class T,class A> struct expand_result {batch<T,A> values;batch_mask<T,A> loaded;std::size_t consumed;};
template<class T,class A> [[nodiscard]] expand_result<T,A> expand_load(std::span<const T> src,batch_mask<T,A> m,T fill={})noexcept{
    using B=batch<T,A>;typename B::array_type a{};a.fill(fill);std::array<bool,B::width> valid{};std::size_t n=0;
    for(std::size_t i=0;i<B::width;++i)if(m[i]&&n<src.size()){a[i]=src[n++];valid[i]=true;}
    return {B::from_array(a),batch_mask<T,A>::from_bools(valid),n};
}
} // namespace simdette
