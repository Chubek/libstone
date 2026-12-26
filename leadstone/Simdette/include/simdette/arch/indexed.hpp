#pragma once
#include "simdette/arch/native/kernels.hpp"
#include <span>
#include <limits>
#include <utility>
namespace simdette {
struct indexed_result {bool sizes_match;std::size_t accessed;};
enum class scatter_policy {ordered, unique_indices};
namespace detail::native {
template<class T,class I,class A>
inline constexpr bool indexed_available=available_type<T,A> &&
    (arm_scalable<A>||risc_scalable<A>) &&
    (std::is_same_v<I,std::uint32_t>||std::is_same_v<I,std::uint64_t>) &&
    sizeof(T)==sizeof(I);
template<class T,class I,class A>
bool indexed_gather(const T* src,std::size_t src_n,const I* ix,std::size_t n,T fill,T* out,I* valid,std::size_t& count)noexcept{
    if constexpr(indexed_available<T,I,A>){
#if defined(SIMDETTE_NATIVE_SVE)
        if constexpr(arm_scalable<A>)return sve_gather(src,src_n,ix,n,fill,out,valid,count);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
        if constexpr(risc_scalable<A>)return rvv_gather(src,src_n,ix,n,fill,out,valid,count);
#endif
    }
    (void)src;(void)src_n;(void)ix;(void)n;(void)fill;(void)out;(void)valid;(void)count;return false;
}
template<class T,class I,class A>
bool indexed_scatter(T* dst,std::size_t dst_n,const I* ix,const T* values,std::size_t n,bool unique,std::size_t& count)noexcept{
    if constexpr(indexed_available<T,I,A>){
#if defined(SIMDETTE_NATIVE_SVE)
        if constexpr(arm_scalable<A>)return sve_scatter(dst,dst_n,ix,values,n,unique,count);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
        if constexpr(risc_scalable<A>)return rvv_scatter(dst,dst_n,ix,values,n,unique,count);
#endif
    }
    (void)dst;(void)dst_n;(void)ix;(void)values;(void)n;(void)unique;(void)count;return false;
}
}
// Element-based unsigned or signed indices, not byte offsets. Invalid lanes
// are filled and optional validity flags receive canonical all-bits masks.
// Index, source, output and validity spans must not overlap.
template<class T,std::integral I,class A=default_arch> requires is_simd_compatible_v<T> && is_simd_compatible_v<I>
[[nodiscard]] indexed_result gather_indexed(std::span<const T> src,std::span<const I> ix,std::span<T> dst,T fill={},std::span<I> validity={})noexcept{
    if(dst.size()!=ix.size()||(!validity.empty()&&validity.size()!=ix.size()))return {false,0};
    std::size_t count=0;
    if(detail::native::indexed_gather<T,I,A>(src.data(),src.size(),ix.data(),ix.size(),fill,dst.data(),validity.empty()?nullptr:validity.data(),count))return {true,count};
    for(std::size_t i=0;i<ix.size();++i){
        bool ok=std::in_range<std::size_t>(ix[i])&&static_cast<std::size_t>(ix[i])<src.size();
        dst[i]=ok?src[static_cast<std::size_t>(ix[i])]:fill;
        if(!validity.empty())validity[i]=detail::truth<I>(ok);
        count+=ok;
    }
    return {true,count};
}
// Ordered policy is default: repeated valid index means last lane wins.
// RVV uses ordered indexed stores. SVE uses scatter only with an explicit
// unique_indices promise; otherwise ordered reference fallback is required.
// All policies check bounds. No input span may alias destination.
template<class T,std::integral I,class A=default_arch> requires is_simd_compatible_v<T> && is_simd_compatible_v<I>
[[nodiscard]] indexed_result scatter_indexed(std::span<T> dst,std::span<const I> ix,std::span<const T> values,scatter_policy policy=scatter_policy::ordered)noexcept{
    if(ix.size()!=values.size())return {false,0};
    std::size_t count=0;
    if(detail::native::indexed_scatter<T,I,A>(dst.data(),dst.size(),ix.data(),values.data(),ix.size(),policy==scatter_policy::unique_indices,count))return {true,count};
    for(std::size_t i=0;i<ix.size();++i)if(std::in_range<std::size_t>(ix[i])){
        auto j=static_cast<std::size_t>(ix[i]);if(j<dst.size()){dst[j]=values[i];++count;}
    }
    return {true,count};
}
} // namespace simdette
