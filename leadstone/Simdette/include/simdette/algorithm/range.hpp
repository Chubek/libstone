#pragma once
#include "simdette/core/masked_memory.hpp"
#include <span>
#include <optional>
#include <functional>
#include <utility>
#include <limits>

namespace simdette {
// Callbacks receive one full batch each. Tail uses a scalar batch, so no
// artificial padding can execute user arithmetic (e.g. divide by zero).
// Input/output spans must not partially overlap; exact aliasing is permitted.
template<class T,class A=default_arch,class F>
bool transform(std::span<const T> src,std::span<T> dst,F&& fn) {
    using B=batch<T,A>;using S=batch<T,scalar>;
    if(dst.size()!=src.size())return false;
    std::size_t i=0;
    for(;src.size()-i>=B::width;i+=B::width)
        fn(B::load_unaligned(src.data()+i)).store_unaligned(dst.data()+i);
    for(;i<src.size();++i)dst[i]=fn(S(src[i]))[0];
    return true;
}
template<class T,class A=default_arch,class F>
bool transform_binary(std::span<const T> a,std::span<const T> b,std::span<T> dst,F&& fn){
    using B=batch<T,A>;using S=batch<T,scalar>;
    if(a.size()!=b.size()||dst.size()!=a.size())return false;
    std::size_t i=0;
    for(;a.size()-i>=B::width;i+=B::width)
        fn(B::load_unaligned(a.data()+i),B::load_unaligned(b.data()+i)).store_unaligned(dst.data()+i);
    for(;i<a.size();++i)dst[i]=fn(S(a[i]),S(b[i]))[0];
    return true;
}
template<class T,class A=default_arch,class F>
[[nodiscard]] std::size_t find_if(std::span<const T> a,F&& predicate){
    using B=batch<T,A>;using S=batch<T,scalar>;
    std::size_t i=0;
    for(;a.size()-i>=B::width;i+=B::width){
        batch_mask<T,A> m(predicate(B::load_unaligned(a.data()+i)));
        if(m.any())return i+m.first_true();
    }
    for(;i<a.size();++i)if(batch_mask<T,scalar>(predicate(S(a[i]))).any())return i;
    return a.size();
}
template<class T,class A=default_arch,class F> [[nodiscard]] std::size_t count_if(std::span<const T> a,F&& predicate){
    using B=batch<T,A>;using S=batch<T,scalar>;std::size_t i=0,total=0;
    for(;a.size()-i>=B::width;i+=B::width)total+=batch_mask<T,A>(predicate(B::load_unaligned(a.data()+i))).count();
    for(;i<a.size();++i)total+=batch_mask<T,scalar>(predicate(S(a[i]))).count();
    return total;
}
// Stable filter, including exact in-place compaction. No output beyond dst.
// Counts all matches even when the destination has insufficient capacity.
template<class T,class A=default_arch,class F>
[[nodiscard]] compact_store_result filter(std::span<const T> a,std::span<T> dst,F&& predicate){
    using B=batch<T,A>;using S=batch<T,scalar>;std::size_t i=0,w=0,total=0;
    for(;a.size()-i>=B::width;i+=B::width){
        auto v=B::load_unaligned(a.data()+i);auto r=compress_store(dst.subspan(w),v,batch_mask<T,A>(predicate(v)));
        w+=r.written;total+=r.matched;
    }
    for(;i<a.size();++i)if(batch_mask<T,scalar>(predicate(S(a[i]))).any()){++total;if(w<dst.size())dst[w++]=a[i];}
    return {w,total};
}
// Strict lane order for deterministic floating-point reference and defined
// modular accumulation of integers.
template<class T> [[nodiscard]] T sum(std::span<const T> a,T init={})noexcept{
    for(T x:a)init=detail::add(init,x);
    return init;
}
template<class T,class A=default_arch> [[nodiscard]] T sum_fast(std::span<const T> a)noexcept{
    if constexpr(detail::native::available_type<T,A>){T r{};if(detail::native::sum<T,A>(a.data(),a.size(),r))return r;}
    using B=batch<T,A>;B acc(T{});std::size_t i=0;
    for(;a.size()-i>=B::width;i+=B::width)acc+=B::load_unaligned(a.data()+i);
    T r=acc.reduce_add();for(;i<a.size();++i)r=detail::add(r,a[i]);return r;
}
template<class T,class A> [[nodiscard]] batch<T,A> inclusive_scan(batch<T,A> b,T init={})noexcept{
    auto a=b.array();for(auto& x:a){init=detail::add(init,x);x=init;}return batch<T,A>::from_array(a);
}
template<class T,class A> [[nodiscard]] batch<T,A> exclusive_scan(batch<T,A> b,T init={})noexcept {
    auto a=b.array();for(auto& x:a){T old=x;x=init;init=detail::add(init,old);}return batch<T,A>::from_array(a);
}
template<class T,class A=default_arch> bool prefix_sum(std::span<const T> a,std::span<T> dst,T init={})noexcept{
    if(a.size()!=dst.size())return false;
    using B=batch<T,A>;std::size_t i=0;
    for(;a.size()-i>=B::width;i+=B::width){auto p=inclusive_scan(B::load_unaligned(a.data()+i),init);init=p[B::width-1];p.store_unaligned(dst.data()+i);}
    for(;i<a.size();++i){init=detail::add(init,a[i]);dst[i]=init;}return true;
}
template<class T> [[nodiscard]] std::optional<std::pair<T,T>> minmax(std::span<const T> a)noexcept{
    if(a.empty())return std::nullopt;
    auto lo=a[0],hi=a[0];for(T x:a){if(x<lo)lo=x;if(x>hi)hi=x;}return std::pair{lo,hi};
}
template<class T,class A=default_arch> [[nodiscard]] std::size_t mismatch(std::span<const T> a,std::span<const T> b)noexcept{
    using B=batch<T,A>;std::size_t n=std::min(a.size(),b.size()),i=0;
    for(;n-i>=B::width;i+=B::width){
        auto m=not_equal(B::load_unaligned(a.data()+i),B::load_unaligned(b.data()+i));
        if(m.any())return i+m.first_true();
    }
    for(;i<n;++i)if(a[i]!=b[i])return i;
    return n;
}
} // namespace simdette
