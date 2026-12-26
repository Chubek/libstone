#pragma once
#include "simdette/arch/native/common.hpp"
#include "simdette/arch/native/neon.hpp"
#include "simdette/arch/native/sve.hpp"
#include "simdette/arch/native/rvv.hpp"

namespace simdette::detail::native {
// Support queries are compile-time, not runtime CPU feature probes. A direct
// explicit native tag shares the requirements of its compilation target.
// Runtime callers use dispatch/runtime.hpp's OS-aware detector.
template<class T,class A> inline constexpr bool available_type=
#if defined(SIMDETTE_NATIVE_NEON64)
    (std::is_same_v<A,neon> && is_simd_compatible_v<T>) ||
#endif
#if defined(SIMDETTE_NATIVE_SVE)
    (arm_scalable<A> && is_simd_compatible_v<T> &&
     (!std::is_same_v<A,sve2>||architecture_traits<sve2>::compiled)) ||
#endif
#if defined(SIMDETTE_NATIVE_RVV)
    (risc_scalable<A> && is_simd_compatible_v<T> && (
      (std::integral<T> && sizeof(T)<=4) ||
# if defined(__riscv_v_elen) && __riscv_v_elen>=64
      std::integral<T> ||
# endif
# if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=32
      std::is_same_v<T,float> ||
# endif
# if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=64
      std::is_same_v<T,double> ||
# endif
      false)) ||
#endif
    false;
template<binary_op Op,class T,class A> inline bool binary(const T* a,const T* b,T* out,std::size_t n)noexcept{
    if constexpr(!available_type<T,A>||!valid_binary<Op,T>){(void)a;(void)b;(void)out;(void)n;return false;}
    else {
#if defined(SIMDETTE_NATIVE_NEON64)
        if constexpr(std::is_same_v<A,neon>)return neon_binary<Op>(a,b,out,n);
#endif
#if defined(SIMDETTE_NATIVE_SVE)
        if constexpr(arm_scalable<A>)return sve_binary<Op>(a,b,out,n);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
        if constexpr(risc_scalable<A>)return rvv_binary<Op>(a,b,out,n);
#endif
        return false;
    }
}
template<compare_op Op,class T,class A> inline bool compare(const T* a,const T* b,T* out,std::size_t n)noexcept{
    if constexpr(!available_type<T,A>){(void)a;(void)b;(void)out;(void)n;return false;}else{
#if defined(SIMDETTE_NATIVE_NEON64)
        if constexpr(std::is_same_v<A,neon>)return neon_compare<Op>(a,b,out,n);
#endif
#if defined(SIMDETTE_NATIVE_SVE)
        if constexpr(arm_scalable<A>)return sve_compare<Op>(a,b,out,n);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
        if constexpr(risc_scalable<A>)return rvv_compare<Op>(a,b,out,n);
#endif
        return false;
    }
}
template<std::floating_point T,class A> inline bool fma(const T* a,const T* b,const T* c,T* out,std::size_t n)noexcept {
    if constexpr(!available_type<T,A>){(void)a;(void)b;(void)c;(void)out;(void)n;return false;}else{
#if defined(SIMDETTE_NATIVE_NEON64)
        if constexpr(std::is_same_v<A,neon>)return neon_fma(a,b,c,out,n);
#endif
#if defined(SIMDETTE_NATIVE_SVE)
        if constexpr(arm_scalable<A>)return sve_fma(a,b,c,out,n);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
        if constexpr(risc_scalable<A>)return rvv_fma(a,b,c,out,n);
#endif
        return false;
    }
}
template<class T,class A> inline bool sum(const T* src,std::size_t n,T& out)noexcept{
    if constexpr(!available_type<T,A>){(void)src;(void)n;(void)out;return false;}else{
#if defined(SIMDETTE_NATIVE_NEON64)
        if constexpr(std::is_same_v<A,neon>)return neon_sum(src,n,out);
#endif
#if defined(SIMDETTE_NATIVE_SVE)
        if constexpr(arm_scalable<A>)return sve_sum(src,n,out);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
        if constexpr(risc_scalable<A>)return rvv_sum(src,n,out);
#endif
        return false;
    }
}
template<class T,class A> inline bool filter_equal(const T* src,std::size_t n,T needle,T* dst,std::size_t cap,std::size_t& written,std::size_t& matched)noexcept {
#if defined(SIMDETTE_NATIVE_SVE)
    if constexpr(available_type<T,A> && arm_scalable<A> && sizeof(T)>=4)
        return sve_filter_equal(src,n,needle,dst,cap,written,matched);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
    if constexpr(available_type<T,A> && risc_scalable<A>)
        return rvv_filter_equal(src,n,needle,dst,cap,written,matched);
#endif
    (void)src;(void)n;(void)needle;(void)dst;(void)cap;(void)written;(void)matched;return false;
}
template<class A> constexpr bool byte_kernel_available=
#if defined(SIMDETTE_NATIVE_NEON64)
    std::is_same_v<A,neon> ||
#endif
#if defined(SIMDETTE_NATIVE_SVE)
    (arm_scalable<A> && (!std::is_same_v<A,sve2>||architecture_traits<sve2>::compiled)) ||
#endif
#if defined(SIMDETTE_NATIVE_RVV)
    risc_scalable<A> ||
#endif
    false;
template<class A> inline std::size_t bytes(const std::uint8_t* p,std::size_t n,std::uint8_t needle,bool count)noexcept {
#if defined(SIMDETTE_NATIVE_NEON64)
    if constexpr(std::is_same_v<A,neon>)return neon_bytes(p,n,needle,count);
#endif
#if defined(SIMDETTE_NATIVE_SVE)
    if constexpr(arm_scalable<A> && byte_kernel_available<A>)return sve_bytes(p,n,needle,count);
#endif
#if defined(SIMDETTE_NATIVE_RVV)
    if constexpr(risc_scalable<A>)return rvv_bytes(p,n,needle,count);
#endif
    std::size_t r=0;for(std::size_t i=0;i<n;++i)if(p[i]==needle){if(!count)return i;++r;}
    return count?r:n;
}
} // namespace simdette::detail::native
