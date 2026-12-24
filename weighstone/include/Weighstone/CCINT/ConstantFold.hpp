#pragma once
#include "IntegerSemantics.hpp"

namespace weighstone::ccint {
// Values with unknown or non-defined outcomes must not be silently folded
// into a numerical constant. Evaluation order here is left-to-right.
inline IntegerResult constant_value(const BitVector& v){return {IntStatus::defined,v};}
inline IntegerResult fold_integer(const IntegerSemantics& semantics,IntOp op,const IntegerResult& lhs,
                                  const std::optional<IntegerResult>& rhs={}) {
    if(!lhs.defined())return lhs;
    if(rhs && !rhs->defined())return *rhs;
    return evaluate_integer(semantics,op,*lhs.value,rhs?rhs->value:std::nullopt);
}
enum class IntComparison { equal, not_equal, less, less_equal, greater, greater_equal };
inline IntegerResult fold_compare(const IntegerSemantics&s,IntComparison op,const IntegerResult&a,const IntegerResult&b) {
    if(!a.defined())return a;
    if(!b.defined())return b;
    auto x=s.interpret(*a.value),y=s.interpret(*b.value);bool result=false;
    switch(op){
    case IntComparison::equal:result=x==y;break;case IntComparison::not_equal:result=x!=y;break;
    case IntComparison::less:result=x<y;break;case IntComparison::less_equal:result=x<=y;break;
    case IntComparison::greater:result=x>y;break;case IntComparison::greater_equal:result=x>=y;break;
    }
    return constant_value(BitVector(1,result?1:0));
}
inline IntegerResult fold_select(const IntegerResult& condition,const IntegerResult& yes,const IntegerResult& no) {
    if(!condition.defined())return condition;
    if(condition.value->width()!=1)throw std::invalid_argument("select needs i1 condition");
    return condition.value->unsigned_value()!=0?yes:no;
}
inline IntegerResult fold_convert(const IntegerSemantics& from,const IntegerSemantics& to,const IntegerResult& value) {
    if(!value.defined())return value;
    return encode_integer(to,from.interpret(*value.value));
}
}
