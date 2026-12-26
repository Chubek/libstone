#pragma once
#include "simdette/core/batch.hpp"
namespace simdette {
// Non-deduced scalar parameter permits normal scalar conversions. Batch/batch
// operators are members; redundant free forwarding overloads caused ambiguity.
#define SIMD_SCALAR_OP(OP) \
template<class T,class A> [[nodiscard]] batch<T,A> operator OP(batch<T,A> const& a,std::type_identity_t<T> b)noexcept{return a OP batch<T,A>(b);} \
template<class T,class A> [[nodiscard]] batch<T,A> operator OP(std::type_identity_t<T> a,batch<T,A> const& b)noexcept{return batch<T,A>(a) OP b;}
SIMD_SCALAR_OP(+)
SIMD_SCALAR_OP(-)
SIMD_SCALAR_OP(*)
SIMD_SCALAR_OP(/)
SIMD_SCALAR_OP(==)
SIMD_SCALAR_OP(!=)
SIMD_SCALAR_OP(<)
SIMD_SCALAR_OP(<=)
SIMD_SCALAR_OP(>)
SIMD_SCALAR_OP(>=)
SIMD_SCALAR_OP(&)
SIMD_SCALAR_OP(|)
SIMD_SCALAR_OP(^)
#undef SIMD_SCALAR_OP
} // namespace simdette
