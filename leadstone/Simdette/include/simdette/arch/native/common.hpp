#pragma once
#include "simdette/setup/config.hpp"
#include "simdette/setup/detect_arch.hpp"
#include "simdette/core/lane.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <limits>

namespace simdette {
// Operation tags are shared by native fixed-batch and scalable span APIs.
enum class binary_op { add, sub, mul, div, rem, bit_and, bit_or, bit_xor, min, max, sat_add, sat_sub };
enum class compare_op { eq, ne, lt, le, gt, ge };

namespace detail::native {
template<binary_op Op,class T> constexpr bool valid_binary =
    (Op!=binary_op::rem && Op!=binary_op::sat_add && Op!=binary_op::sat_sub) || std::integral<T>;
template<binary_op Op,class T> constexpr T scalar_binary(T a,T b)noexcept {
    static_assert(valid_binary<Op,T>);
    if constexpr(Op==binary_op::add)return detail::add(a,b);
    else if constexpr(Op==binary_op::sub)return detail::sub(a,b);
    else if constexpr(Op==binary_op::mul)return detail::mul(a,b);
    else if constexpr(Op==binary_op::div)return detail::div(a,b);
    else if constexpr(Op==binary_op::rem)return detail::rem(a,b);
    else if constexpr(Op==binary_op::bit_and)return from_bits<T>(static_cast<lane_bits_t<T>>(bits(a)&bits(b)));
    else if constexpr(Op==binary_op::bit_or)return from_bits<T>(static_cast<lane_bits_t<T>>(bits(a)|bits(b)));
    else if constexpr(Op==binary_op::bit_xor)return from_bits<T>(static_cast<lane_bits_t<T>>(bits(a)^bits(b)));
    else if constexpr(Op==binary_op::min)return a<b?a:b;
    else if constexpr(Op==binary_op::max)return a>b?a:b;
    else if constexpr(Op==binary_op::sat_add)return detail::sat_add(a,b);
    else return detail::sat_sub(a,b);
}
template<compare_op Op,class T> constexpr bool scalar_compare(T a,T b)noexcept {
    if constexpr(Op==compare_op::eq)return a==b;
    else if constexpr(Op==compare_op::ne)return a!=b;
    else if constexpr(Op==compare_op::lt)return a<b;
    else if constexpr(Op==compare_op::le)return a<=b;
    else if constexpr(Op==compare_op::gt)return a>b;
    else return a>=b;
}
template<class T> constexpr bool bit_op(binary_op op)noexcept {
    return op==binary_op::bit_and||op==binary_op::bit_or||op==binary_op::bit_xor;
}
template<class A> inline constexpr bool arm_scalable=std::is_same_v<A,sve>||std::is_same_v<A,sve2>;
template<class A> inline constexpr bool risc_scalable=std::is_same_v<A,rvv>;
} // namespace detail::native
} // namespace simdette
