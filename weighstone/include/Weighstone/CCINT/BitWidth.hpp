#pragma once
#include "AbstractBitVector.hpp"

namespace weighstone::ccint {
inline unsigned unsigned_bits(const BigInt& n) {
    if(n<0)throw std::invalid_argument("negative unsigned value");
    return n==0?1:boost::multiprecision::msb(n)+1;
}
inline unsigned signed_bits(const BigInt& n) {
    const BigInt magnitude=n<0?BigInt(-n-1):n;
    return magnitude==0?1:boost::multiprecision::msb(magnitude)+2;
}
inline std::optional<unsigned> required_bits(const Interval& range,Signedness sign) {
    if(range.empty()||!range.lower()||!range.upper())return {};
    if(sign==Signedness::unsigned_integer) {
        if(*range.lower()<0)return {};
        return unsigned_bits(*range.upper());
    }
    return std::max(signed_bits(*range.lower()),signed_bits(*range.upper()));
}
inline std::optional<unsigned> required_bits(const AbstractBitVector& value,Signedness sign) {
    return required_bits(sign==Signedness::signed_integer?value.range().signed_hull():value.range().unsigned_hull(),sign);
}
// Prove truncation followed by matching sign/zero extension preserves every
// represented value. A false result means insufficient proof, not a witness.
inline bool can_narrow(const AbstractBitVector& value,unsigned width,Signedness sign) {
    if(!width||width>value.width())throw std::invalid_argument("invalid narrowing width");
    if(value.empty())return true;
    auto bits=required_bits(value,sign);return bits&&*bits<=width;
}
}
