#pragma once
#include "simdette/core/traits.hpp"
#include <bit>
#include <concepts>
#include <limits>
#include <type_traits>
#include <cstdint>
#include <climits>

namespace simdette::detail {
static_assert(CHAR_BIT==8 && sizeof(float)==4 && sizeof(double)==8 && std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559, "Simdette requires 8-bit bytes and IEEE binary32/binary64");
template<std::size_t N> struct unsigned_by_size;
template<> struct unsigned_by_size<1> {using type=std::uint8_t;};
template<> struct unsigned_by_size<2> {using type=std::uint16_t;};
template<> struct unsigned_by_size<4> {using type=std::uint32_t;};
template<> struct unsigned_by_size<8> {using type=std::uint64_t;};
template<class T> using lane_bits_t=typename unsigned_by_size<sizeof(T)>::type;
template<class T> constexpr lane_bits_t<T> bits(T v) noexcept {return std::bit_cast<lane_bits_t<T>>(v);}
template<class T> constexpr T from_bits(lane_bits_t<T> v) noexcept {return std::bit_cast<T>(v);}
template<class T> constexpr T truth(bool b) noexcept {
    return from_bits<T>(b?std::numeric_limits<lane_bits_t<T>>::max():lane_bits_t<T>{});
}
template<class T> constexpr T add(T a,T b) noexcept {
    if constexpr(std::integral<T>) return from_bits<T>(static_cast<lane_bits_t<T>>(std::uint64_t(bits(a))+std::uint64_t(bits(b))));
    else return a+b;
}
template<class T> constexpr T sub(T a,T b) noexcept {
    if constexpr(std::integral<T>) return from_bits<T>(static_cast<lane_bits_t<T>>(std::uint64_t(bits(a))-std::uint64_t(bits(b))));
    else return a-b;
}
template<class T> constexpr T mul(T a,T b) noexcept {
    if constexpr(std::integral<T>) return from_bits<T>(static_cast<lane_bits_t<T>>(std::uint64_t(bits(a))*std::uint64_t(bits(b))));
    else return a*b;
}
// Total integer division/remainder; avoid signed overflow and zero UB.
template<class T> constexpr T div(T a,T b) noexcept {
    if constexpr(std::integral<T>) {
        if(b==0) return 0;
        if constexpr(std::signed_integral<T>) if(a==std::numeric_limits<T>::min() && b==T(-1)) return a;
    }
    return static_cast<T>(a/b);
}
template<std::integral T> constexpr T rem(T a,T b) noexcept {
    if(b==0) return 0;
    if constexpr(std::signed_integral<T>) if(a==std::numeric_limits<T>::min() && b==T(-1)) return 0;
    return static_cast<T>(a%b);
}
template<std::integral T> constexpr T shift_left(T v,unsigned n) noexcept {
    if(n>=sizeof(T)*8) return 0;
    return from_bits<T>(static_cast<lane_bits_t<T>>(std::uint64_t(bits(v))<<n));
}
template<std::integral T> constexpr T shift_right(T v,unsigned n) noexcept {
    constexpr unsigned B=sizeof(T)*8;
    if(n>=B) {if constexpr(std::signed_integral<T>) return v<0?T(-1):T(0); else return 0;}
    return static_cast<T>(v>>n); // C++20 signed right shift is arithmetic
}
template<std::integral T> constexpr T shift_logical(T v,unsigned n) noexcept {
    return n>=sizeof(T)*8?T(0):from_bits<T>(static_cast<lane_bits_t<T>>(bits(v)>>n));
}
template<std::integral T> constexpr T sat_add(T a,T b) noexcept {
    constexpr auto hi=std::numeric_limits<T>::max(), lo=std::numeric_limits<T>::min();
    if constexpr(std::unsigned_integral<T>) {if(b>hi-a)return hi;}
    else {if(b>0 && a>hi-b)return hi; if(b<0 && a<lo-b)return lo;}
    return static_cast<T>(a+b);
}
template<std::integral T> constexpr T sat_sub(T a,T b) noexcept {
    constexpr auto hi=std::numeric_limits<T>::max(), lo=std::numeric_limits<T>::min();
    if constexpr(std::unsigned_integral<T>) {if(a<b)return 0;}
    else {if(b<0 && a>hi+b)return hi; if(b>0 && a<lo+b)return lo;}
    return static_cast<T>(a-b);
}
template<std::integral T> constexpr T sat_mul(T a,T b) noexcept {
    constexpr auto hi=std::numeric_limits<T>::max(), lo=std::numeric_limits<T>::min();
    if(a==0||b==0)return 0;
    if constexpr(std::unsigned_integral<T>) {if(a>hi/b)return hi;}
    else {
        if(a>0) {if(b>0 && a>hi/b)return hi; if(b<0 && b<lo/a)return lo;}
        else {if(b>0 && a<lo/b)return lo; if(b<0 && a<hi/b)return hi;}
    }
    return static_cast<T>(a*b);
}
} // namespace simdette::detail
