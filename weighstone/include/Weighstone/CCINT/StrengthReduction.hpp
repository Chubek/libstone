#pragma once
#include "BitWidth.hpp"
#include "Counterexample.hpp"

namespace weighstone::ccint {
struct StrengthReduction {
    ProofStatus status=ProofStatus::Unknown;
    std::optional<IntOp> replacement;
    unsigned shift=0;
    std::string reason;
};
inline std::optional<unsigned> positive_power_shift(const BigInt& factor){
    if(factor<=0||(factor&(factor-1))!=0)return {};
    return boost::multiprecision::msb(factor);
}
// Rewrites x * 2^k to x << k under the explicit integer policy. The
// nonwrapping case is deliberately approved only after proving no overflow.
inline StrengthReduction multiply_by_power_of_two(const IntegerSemantics& s,const AbstractBitVector& x,const BigInt& factor){
    if(x.width()!=s.width)throw std::invalid_argument("strength reduction width");
    auto shift=positive_power_shift(factor);
    if(!shift||*shift>=s.width||!s.fits(factor))return {ProofStatus::Unknown,{},0,"factor is not a representable shift power"};
    if(x.empty())return {ProofStatus::Unreachable,{},0,"empty input"};
    auto range=s.signedness==Signedness::signed_integer?x.range().signed_hull():x.range().unsigned_hull();
    if(s.reject_negative_left_shift&&(!range.lower()||*range.lower()<0))return {ProofStatus::Unknown,{},0,"negative left shift not excluded"};
    if(s.overflow!=OverflowMode::wrapping){
        auto product=range.scale(factor);
        if(!product.lower()||!product.upper()||!s.fits(*product.lower())||!s.fits(*product.upper()))
            return {ProofStatus::Unknown,{},0,"overflow not excluded"};
    }
    return {ProofStatus::Proven,IntOp::shl,*shift,"equivalent power-of-two shift"};
}
inline StrengthReduction divide_by_power_of_two(const IntegerSemantics&s,const AbstractBitVector&x,const BigInt& divisor){
    if(x.width()!=s.width)throw std::invalid_argument("strength reduction width");
    auto shift=positive_power_shift(divisor);
    if(!shift||*shift>=s.width||!s.fits(divisor))return {ProofStatus::Unknown,{},0,"not a representable power-of-two divisor"};
    if(x.empty())return {ProofStatus::Unreachable,{},0,"empty input"};
    if(s.signedness==Signedness::signed_integer){
        auto range=x.range().signed_hull();
        if(*shift!=0&&(!range.lower()||*range.lower()<0))return {ProofStatus::Unknown,{},0,"arithmetic shift rounds negative values differently"};
        return {ProofStatus::Proven,IntOp::ashr,*shift,"nonnegative signed division or identity"};
    }
    return {ProofStatus::Proven,IntOp::lshr,*shift,"unsigned division by power of two"};
}
}
