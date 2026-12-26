#pragma once
#include "simdette/algorithm/range.hpp"
#include "simdette/arch/native/kernels.hpp"

namespace simdette {
// Availability describes compiled implementation, not hardware detection.
template<class T,class A=default_arch> inline constexpr bool native_range_available=detail::native::available_type<T,A>;
template<binary_op Op,class T,class A=default_arch> inline constexpr bool native_binary_available=
    native_range_available<T,A> && detail::native::valid_binary<Op,T> &&
    !(std::floating_point<T> && detail::native::bit_op<T>(Op)) &&
    !(std::is_same_v<A,neon> && std::integral<T> &&
      (Op==binary_op::div||Op==binary_op::rem||(Op==binary_op::mul&&sizeof(T)==8))) &&
    !(detail::native::arm_scalable<A> && std::integral<T> &&
      (Op==binary_op::rem||(Op==binary_op::div&&sizeof(T)<4)));

template<class A> [[nodiscard]] std::size_t native_vector_bytes()noexcept {
#if defined(SIMDETTE_NATIVE_SVE)
    if constexpr(detail::native::arm_scalable<A> && detail::native::byte_kernel_available<A>)return svcntb();
#endif
#if defined(SIMDETTE_NATIVE_RVV)
    if constexpr(std::is_same_v<A,rvv>)return __riscv_vsetvlmax_e8m1();
#endif
    if constexpr(architecture_traits<A>::compiled && !architecture_traits<A>::scalable)return architecture_traits<A>::bytes;
    return 0;
}
template<class T,class A=default_arch> [[nodiscard]] std::size_t native_lanes()noexcept {
    auto n=native_vector_bytes<A>()/sizeof(T);return n?n:batch<T,A>::width;
}
// Iterates actual vector-length-sized slices, including a bounded final tail.
template<class T,class A=default_arch,class F> void for_each_scalable_chunk(std::span<T> a,F&& f) {
    auto w=native_lanes<T,A>();for(std::size_t i=0;i<a.size();){auto n=std::min(w,a.size()-i);f(a.subspan(i,n));i+=n;}
}

// General length-agnostic range operation. SVE uses whilelt predicates;
// RVV uses actual vsetvl results; NEON processes registers then scalar tail.
// Exact in-place aliasing is safe; partial overlaps are not supported.
template<binary_op Op,class T,class A=default_arch> requires detail::native::valid_binary<Op,T>
bool scalable_binary(std::span<const T> a,std::span<const T> b,std::span<T> out)noexcept {
    if(a.size()!=b.size()||a.size()!=out.size())return false;
    if constexpr(native_range_available<T,A>)if(detail::native::binary<Op,T,A>(a.data(),b.data(),out.data(),a.size()))return true;
    return transform_binary<T,A>(a,b,out,[](auto x,auto y){
        if constexpr(Op==binary_op::add)return x+y;
        else if constexpr(Op==binary_op::sub)return x-y;
        else if constexpr(Op==binary_op::mul)return x*y;
        else if constexpr(Op==binary_op::div)return x/y;
        else if constexpr(Op==binary_op::rem)return x%y;
        else if constexpr(Op==binary_op::bit_and)return x&y;
        else if constexpr(Op==binary_op::bit_or)return x|y;
        else if constexpr(Op==binary_op::bit_xor)return x^y;
        else return x.zip(y,detail::native::scalar_binary<Op,T>);
    });
}
#define SIMD_SCALABLE_BINARY(NAME,OP) \
template<class T,class A=default_arch> requires detail::native::valid_binary<binary_op::OP,T> \
bool scalable_##NAME(std::span<const T> a,std::span<const T> b,std::span<T> out)noexcept {return scalable_binary<binary_op::OP,T,A>(a,b,out);}
SIMD_SCALABLE_BINARY(add,add)
SIMD_SCALABLE_BINARY(sub,sub)
SIMD_SCALABLE_BINARY(mul,mul)
SIMD_SCALABLE_BINARY(div,div)
SIMD_SCALABLE_BINARY(rem,rem)
SIMD_SCALABLE_BINARY(bit_and,bit_and)
SIMD_SCALABLE_BINARY(bit_or,bit_or)
SIMD_SCALABLE_BINARY(bit_xor,bit_xor)
SIMD_SCALABLE_BINARY(min,min)
SIMD_SCALABLE_BINARY(max,max)
SIMD_SCALABLE_BINARY(sat_add,sat_add)
SIMD_SCALABLE_BINARY(sat_sub,sat_sub)
#undef SIMD_SCALABLE_BINARY

// Result contains the legacy all-bits-true T masks, never floating 1.0.
template<compare_op Op,class T,class A=default_arch>
bool scalable_compare(std::span<const T> a,std::span<const T> b,std::span<T> masks)noexcept {
    if(a.size()!=b.size()||a.size()!=masks.size())return false;
    if constexpr(native_range_available<T,A>)if(detail::native::compare<Op,T,A>(a.data(),b.data(),masks.data(),a.size()))return true;
    return transform_binary<T,A>(a,b,masks,[](auto x,auto y){
        if constexpr(Op==compare_op::eq)return x==y;
        else if constexpr(Op==compare_op::ne)return x!=y;
        else if constexpr(Op==compare_op::lt)return x<y;
        else if constexpr(Op==compare_op::le)return x<=y;
        else if constexpr(Op==compare_op::gt)return x>y;
        else return x>=y;
    });
}
template<std::floating_point T,class A=default_arch>
bool scalable_fma(std::span<const T> a,std::span<const T> b,std::span<const T> c,std::span<T> out)noexcept{
    if(a.size()!=b.size()||a.size()!=c.size()||a.size()!=out.size())return false;
    if constexpr(native_range_available<T,A>)if(detail::native::fma<T,A>(a.data(),b.data(),c.data(),out.data(),a.size()))return true;
    for(std::size_t i=0;i<a.size();++i)out[i]=std::fma(a[i],b[i],c[i]);
    return true;
}
template<class T,class A=default_arch> [[nodiscard]] T scalable_sum_fast(std::span<const T> a)noexcept{
    return sum_fast<T,A>(a);
}
template<class T,class A=default_arch> [[nodiscard]] compact_store_result scalable_filter_equal(std::span<const T> src,T needle,std::span<T> dst)noexcept{
    std::size_t written=0,matched=0;
    if(detail::native::filter_equal<T,A>(src.data(),src.size(),needle,dst.data(),dst.size(),written,matched))return {written,matched};
    return filter<T,A>(src,dst,[needle](auto x){return equal(x,decltype(x)(needle));});
}
} // namespace simdette
