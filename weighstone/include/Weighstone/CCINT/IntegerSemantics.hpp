#pragma once
#include "BitVector.hpp"
#include <optional>

namespace weighstone::ccint {
enum class Signedness { unsigned_integer, signed_integer };
enum class OverflowMode { wrapping, trapping, saturating, undefined, poison };
enum class ExceptionalMode { trapping, undefined, poison };
enum class ShiftMode { invalid, totalizing, modulo_width };
enum class IntStatus { defined, trap, undefined, poison, unknown };
enum class IntOp { add, sub, mul, div, rem, neg, shl, lshr, ashr, bit_and, bit_or, bit_xor, bit_not };
struct IntegerSemantics {
    unsigned width;
    Signedness signedness = Signedness::signed_integer;
    OverflowMode overflow = OverflowMode::wrapping;
    ExceptionalMode exceptional = ExceptionalMode::trapping;
    ShiftMode shifts = ShiftMode::invalid;
    bool reject_negative_left_shift = false;
    BigInt minimum() const {
        (void)BitVector(width,0);
        return signedness==Signedness::signed_integer ? BigInt(-power_of_two(width-1)) : BigInt(0);
    }
    BigInt maximum() const {
        (void)BitVector(width,0);
        return power_of_two(signedness==Signedness::signed_integer?width-1:width)-1;
    }
    BigInt interpret(const BitVector& v) const {
        if(v.width()!=width) throw std::invalid_argument("integer semantics width mismatch");
        return signedness==Signedness::signed_integer?v.signed_value():v.unsigned_value();
    }
    bool fits(const BigInt& n) const { return n>=minimum() && n<=maximum(); }
    friend bool operator==(const IntegerSemantics&,const IntegerSemantics&)=default;
};
struct IntegerResult {
    IntStatus status=IntStatus::unknown;
    std::optional<BitVector> value;
    bool overflow=false, division_by_zero=false, invalid_shift=false;
    bool defined() const noexcept { return status==IntStatus::defined && value.has_value(); }
};
inline IntStatus exceptional_status(ExceptionalMode mode) {
    switch(mode) {
    case ExceptionalMode::trapping:return IntStatus::trap;
    case ExceptionalMode::undefined:return IntStatus::undefined;
    case ExceptionalMode::poison:return IntStatus::poison;
    }
    throw std::invalid_argument("invalid exceptional mode");
}
inline IntegerResult encode_integer(const IntegerSemantics& s,const BigInt& value) {
    if(s.fits(value)) return {IntStatus::defined,BitVector(s.width,value),false,false,false};
    switch(s.overflow) {
    case OverflowMode::wrapping:return {IntStatus::defined,BitVector(s.width,value),true,false,false};
    case OverflowMode::saturating:return {IntStatus::defined,BitVector(s.width,value<s.minimum()?s.minimum():s.maximum()),true,false,false};
    case OverflowMode::trapping:return {IntStatus::trap,{},true,false,false};
    case OverflowMode::undefined:return {IntStatus::undefined,{},true,false,false};
    case OverflowMode::poison:return {IntStatus::poison,{},true,false,false};
    }
    throw std::invalid_argument("invalid overflow mode");
}
// The shift count is a mathematical integer, independently of operand
// interpretation. Totalized overshifts match CCINT's explicit bitvector rules.
inline IntegerResult integer_shift(const IntegerSemantics& s,IntOp op,const BitVector& a,BigInt count) {
    const BigInt x=s.interpret(a);
    if(op!=IntOp::shl && op!=IntOp::lshr && op!=IntOp::ashr) throw std::invalid_argument("not a shift");
    if(count<0 || (op==IntOp::shl && s.reject_negative_left_shift && x<0) ||
       (count>=s.width && s.shifts==ShiftMode::invalid))
        return {exceptional_status(s.exceptional),{},false,false,true};
    if(count>=s.width && s.shifts==ShiftMode::totalizing) {
        const auto v=op==IntOp::shl?a.shl(s.width):op==IntOp::lshr?a.lshr(s.width):a.ashr(s.width);
        return {IntStatus::defined,v,false,false,false};
    }
    if(s.shifts==ShiftMode::modulo_width) count=euclidean_mod(count,BigInt(s.width));
    if(count>=s.width) throw std::invalid_argument("invalid shift semantics");
    auto n=count.convert_to<unsigned>();
    if(op==IntOp::shl) return encode_integer(s,BigInt(x*power_of_two(n)));
    return {IntStatus::defined,op==IntOp::lshr?a.lshr(n):a.ashr(n),false,false,false};
}
inline IntegerResult evaluate_integer(const IntegerSemantics& s,IntOp op,const BitVector& a,
                                     const std::optional<BitVector>& b={}) {
    const BigInt x=s.interpret(a);
    if(op==IntOp::neg || op==IntOp::bit_not) {
        if(b) throw std::invalid_argument("unary integer arity");
        return op==IntOp::neg?encode_integer(s,BigInt(-x)):IntegerResult{IntStatus::defined,a.bit_not()};
    }
    if(!b) throw std::invalid_argument("binary integer arity");
    const BigInt y=s.interpret(*b);
    switch(op) {
    case IntOp::add:return encode_integer(s,BigInt(x+y));
    case IntOp::sub:return encode_integer(s,BigInt(x-y));
    case IntOp::mul:return encode_integer(s,BigInt(x*y));
    case IntOp::div:case IntOp::rem:
        if(y==0) return {exceptional_status(s.exceptional),{},false,true,false};
        if(op==IntOp::rem && !s.fits(BigInt(x/y))) {
            // The quotient overflow also invalidates remainder for non-total
            // policies, matching the common paired div/rem contract.
            auto q=encode_integer(s,BigInt(x/y));
            if(!q.defined()) return q;
            return {IntStatus::defined,BitVector(s.width,x%y),true,false,false};
        }
        return encode_integer(s,op==IntOp::div?BigInt(x/y):BigInt(x%y));
    case IntOp::shl:case IntOp::lshr:case IntOp::ashr:return integer_shift(s,op,a,b->unsigned_value());
    case IntOp::bit_and:return {IntStatus::defined,a&*b};
    case IntOp::bit_or:return {IntStatus::defined,a|*b};
    case IntOp::bit_xor:return {IntStatus::defined,a^*b};
    default:throw std::invalid_argument("unsupported integer operation");
    }
}
}
