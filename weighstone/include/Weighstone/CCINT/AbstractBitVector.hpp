#pragma once
#include "WrappedInterval.hpp"
#include "KnownBits.hpp"
#include "IntegerSemantics.hpp"
#include <set>

namespace weighstone::ccint {
// Extract bits common to every value of a contiguous interval via its
// longest common high prefix, then join over all disjoint parts.
inline KnownBits range_known_bits(const WrappedInterval& range) {
    const auto w=range.width();std::optional<KnownBits> out;
    const BigInt mask=power_of_two(w)-1;
    for(const auto& p:range.parts()) {
        const BigInt diff=*p.lower()^*p.upper();
        const unsigned n=diff==0?0:boost::multiprecision::msb(diff)+1;
        const BigInt common_mask=mask^(power_of_two(n)-1);
        KnownBits k(w,common_mask&(*p.lower()^mask),common_mask&*p.lower());
        out=out?out->join(k):k;
    }
    return out.value_or(KnownBits(w));
}
class AbstractBitVector {
    WrappedInterval range_;
    KnownBits bits_;
    void reduce() {
        if(range_.empty())return;
        const auto inferred=range_known_bits(range_);
        const BigInt zero=inferred.known_zero()|bits_.known_zero(),one=inferred.known_one()|bits_.known_one();
        if((zero&one)!=0){range_=WrappedInterval::bottom(width());return;}
        bits_=KnownBits(width(),zero,one);
        const BigInt upper=(power_of_two(width())-1)^zero;
        range_=range_.meet(WrappedInterval(width(),{Interval(one,upper)}));
    }
    void compatible(const AbstractBitVector& b)const{if(width()!=b.width())throw std::invalid_argument("width mismatch");}
    template<class F> AbstractBitVector bitwise(const AbstractBitVector& b,F op)const {
        compatible(b);if(empty()||b.empty())return bottom(width());
        return {WrappedInterval::top(width()),op(bits_,b.bits_)};
    }
public:
    AbstractBitVector(WrappedInterval range,KnownBits bits):range_(std::move(range)),bits_(std::move(bits)){
        if(range_.width()!=bits_.width())throw std::invalid_argument("width mismatch");
        reduce();
    }
    static AbstractBitVector top(unsigned w){return {WrappedInterval::top(w),KnownBits(w)};}
    static AbstractBitVector bottom(unsigned w){return {WrappedInterval::bottom(w),KnownBits(w)};}
    static AbstractBitVector point(const BitVector& v){return {WrappedInterval::point(v),KnownBits::constant(v)};}
    unsigned width()const{return range_.width();}
    bool empty()const{return range_.empty();}
    const auto& range()const{return range_;}
    const auto& bits()const{return bits_;}
    bool contains(const BitVector& x)const{
        return range_.contains(x) && (x.unsigned_value()&bits_.known_zero())==0 &&
               (x.unsigned_value()&bits_.known_one())==bits_.known_one();
    }
    AbstractBitVector meet(const AbstractBitVector& b)const{
        compatible(b);if(empty()||b.empty())return bottom(width());
        BigInt zero=bits_.known_zero()|b.bits_.known_zero(),one=bits_.known_one()|b.bits_.known_one();
        if((zero&one)!=0)return bottom(width());
        return {range_.meet(b.range_),KnownBits(width(),zero,one)};
    }
    AbstractBitVector join(const AbstractBitVector& b)const{
        compatible(b);if(empty())return b;if(b.empty())return *this;
        return {range_.join(b.range_),bits_.join(b.bits_)};
    }
    AbstractBitVector add(const AbstractBitVector& b)const{
        compatible(b);return {range_.add(b.range_),KnownBits(width())};
    }
    AbstractBitVector sub(const AbstractBitVector& b)const{
        compatible(b);return {range_.sub(b.range_),KnownBits(width())};
    }
    AbstractBitVector mul(const AbstractBitVector& b)const{
        compatible(b);return {range_.mul(b.range_),KnownBits(width())};
    }
    AbstractBitVector bit_and(const AbstractBitVector& b)const{return bitwise(b,[](const auto&a,const auto&r){return a.bit_and(r);});}
    AbstractBitVector bit_or(const AbstractBitVector& b)const{return bitwise(b,[](const auto&a,const auto&r){return a.bit_or(r);});}
    AbstractBitVector bit_xor(const AbstractBitVector& b)const{return bitwise(b,[](const auto&a,const auto&r){return a.bit_xor(r);});}
    AbstractBitVector trunc(unsigned w)const{
        if(w>width()||!w)throw std::invalid_argument("invalid truncation");
        auto r=WrappedInterval::bottom(w);
        for(const auto&p:range_.parts())r=r.join(WrappedInterval::from_math(w,p));
        return {r,KnownBits(w,bits_.known_zero(),bits_.known_one())};
    }
    AbstractBitVector zext(unsigned w)const{
        if(w<width())throw std::invalid_argument("invalid zero extension");
        (void)BitVector(w,0);
        return {WrappedInterval(w,range_.parts(),false),KnownBits(w,bits_.known_zero()|(power_of_two(w)-power_of_two(width())),bits_.known_one())};
    }
    AbstractBitVector sext(unsigned w)const{
        if(w<width())throw std::invalid_argument("invalid sign extension");
        (void)BitVector(w,0);
        const BigInt high=power_of_two(w)-power_of_two(width()),sign=power_of_two(width()-1);
        BigInt z=bits_.known_zero(),o=bits_.known_one();
        if((z&sign)!=0)z|=high;
        if((o&sign)!=0)o|=high;
        return {WrappedInterval::from_math(w,range_.signed_hull()),KnownBits(w,z,o)};
    }
};

struct AbstractTransfer {
    AbstractBitVector values; // may-defined results only
    std::set<IntStatus> exceptional;
    bool may_overflow=false,must_overflow=false,complete=false;
};
// Bounded exact evaluation on the represented sets, falling back to sound
// interval/known-bit transfer or top. Exceptional outcomes remain separate
// from result bits, so poison cannot masquerade as an ordinary value.
inline AbstractTransfer abstract_evaluate(const IntegerSemantics& s,IntOp op,const AbstractBitVector& lhs,
                                         const std::optional<AbstractBitVector>& rhs={},std::size_t case_budget=4096){
    if(lhs.width()!=s.width||(rhs&&rhs->width()!=s.width))throw std::invalid_argument("abstract semantics width");
    const bool unary=op==IntOp::neg||op==IntOp::bit_not;
    if(unary==rhs.has_value())throw std::invalid_argument("abstract operation arity");
    AbstractTransfer out{AbstractBitVector::bottom(s.width),{},false,false,false};
    if(lhs.empty()||(rhs&&rhs->empty())){out.complete=true;return out;}
    auto cardinality=[](const AbstractBitVector& value){
        BigInt n=0;for(const auto&p:value.range().parts())n+=*p.upper()-*p.lower()+1;return n;
    };
    if(cardinality(lhs)*(rhs?cardinality(*rhs):BigInt(1))<=case_budget){
        bool any=false,all_overflow=true;
        auto observe=[&](const BitVector& a,const std::optional<BitVector>& b){
            auto r=evaluate_integer(s,op,a,b);any=true;
            out.may_overflow|=r.overflow;all_overflow&=r.overflow;
            if(r.defined())out.values=out.values.join(AbstractBitVector::point(*r.value));
            else out.exceptional.insert(r.status);
        };
        for(const auto&p:lhs.range().parts())for(BigInt x=*p.lower();x<=*p.upper();++x){
            BitVector a(s.width,x);if(!lhs.contains(a))continue;
            if(!rhs)observe(a,{});
            else for(const auto&q:rhs->range().parts())for(BigInt y=*q.lower();y<=*q.upper();++y){
                BitVector b(s.width,y);if(rhs->contains(b))observe(a,b);
            }
        }
        out.complete=true;out.must_overflow=any&&all_overflow;return out;
    }
    if(op==IntOp::bit_and||op==IntOp::bit_or||op==IntOp::bit_xor){
        out.values=op==IntOp::bit_and?lhs.bit_and(*rhs):op==IntOp::bit_or?lhs.bit_or(*rhs):lhs.bit_xor(*rhs);return out;
    }
    if(op==IntOp::bit_not){
        out.values={WrappedInterval::top(s.width),KnownBits(s.width,lhs.bits().known_one(),lhs.bits().known_zero())};return out;
    }
    auto hull=[&](const AbstractBitVector& v){return s.signedness==Signedness::signed_integer?v.range().signed_hull():v.range().unsigned_hull();};
    if(op==IntOp::add||op==IntOp::sub||op==IntOp::mul||op==IntOp::neg){
        auto a=hull(lhs);Interval result;
        if(op==IntOp::neg)result=a.negate();
        else {auto b=hull(*rhs);result=op==IntOp::add?a.add(b):op==IntOp::sub?a.sub(b):a.mul(b);}
        const BigInt lo=s.minimum(),hi=s.maximum();
        out.may_overflow=*result.lower()<lo||*result.upper()>hi;
        out.must_overflow=*result.upper()<lo||*result.lower()>hi;
        if(s.overflow==OverflowMode::wrapping){
            if(op==IntOp::add)out.values=lhs.add(*rhs);else if(op==IntOp::sub)out.values=lhs.sub(*rhs);
            else if(op==IntOp::mul)out.values=lhs.mul(*rhs);
            else out.values={WrappedInterval::from_math(s.width,result),KnownBits(s.width)};
        }else if(s.overflow==OverflowMode::saturating){
            BigInt lower=std::clamp(*result.lower(),lo,hi),upper=std::clamp(*result.upper(),lo,hi);
            out.values={WrappedInterval::from_math(s.width,Interval(lower,upper)),KnownBits(s.width)};
        }else{
            out.values={WrappedInterval::from_math(s.width,result.meet(Interval(lo,hi))),KnownBits(s.width)};
            if(out.may_overflow){
                auto status=s.overflow==OverflowMode::trapping?IntStatus::trap:s.overflow==OverflowMode::undefined?IntStatus::undefined:IntStatus::poison;
                out.exceptional.insert(status);
            }
        }
        return out;
    }
    // A conservative fallback for large abstract div/rem/shift sets.
    // The top value includes all possible defined outcomes; flag potential
    // exceptions rather than inferring safety from missing range precision.
    out.values=AbstractBitVector::top(s.width);out.may_overflow=true;
    out.exceptional.insert(exceptional_status(s.exceptional));
    if(s.overflow==OverflowMode::trapping)out.exceptional.insert(IntStatus::trap);
    if(s.overflow==OverflowMode::undefined)out.exceptional.insert(IntStatus::undefined);
    if(s.overflow==OverflowMode::poison)out.exceptional.insert(IntStatus::poison);
    return out;
}
}
