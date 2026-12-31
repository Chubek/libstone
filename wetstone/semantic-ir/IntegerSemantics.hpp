#pragma once
#include "Verifier.hpp"
namespace wetstone::semantic {
// Concrete, host-UB-free two's-complement integer profile for 1--64 bits.
// Raw values are canonical low bits. Signedness is part of the type.
struct BitValue {
    std::uint64_t bits=0;unsigned width=1;bool is_signed=false;
    static constexpr std::uint64_t mask(unsigned w){
        if(!w||w>64)throw std::invalid_argument("unsupported concrete integer width");
        return w==64?UINT64_MAX:(std::uint64_t{1}<<w)-1;
    }
    static BitValue raw(std::uint64_t bits,unsigned w,bool sign=false){return {bits&mask(w),w,sign};}
    static BitValue immediate(std::int64_t n,const Type& type){
        if(!immediate_fits(n,type)||type.bits>64)throw std::invalid_argument("integer immediate outside concrete profile");
        return raw(static_cast<std::uint64_t>(n),type.bits,type.signed_integer);
    }
    Type type()const{return integer_type(width,is_signed);}
    void validate()const{if(bits&~mask(width))throw std::invalid_argument("noncanonical integer bit pattern");}
    bool negative()const{validate();return is_signed&&bool(bits&(std::uint64_t{1}<<(width-1)));}
    std::uint64_t magnitude()const{return negative()?(-bits)&mask(width):bits;}
    std::optional<std::int64_t> as_int64()const{
        validate();auto m=magnitude();
        if(negative())return m==(std::uint64_t{1}<<63)?INT64_MIN:-static_cast<std::int64_t>(m);
        if(m>INT64_MAX)return {};
        return static_cast<std::int64_t>(m);
    }
    friend bool operator==(const BitValue&,const BitValue&)=default;
};
enum class IntegerStatus { Value, Trap, Undefined, Unrepresentable, Unsupported };
struct IntegerResult {IntegerStatus status=IntegerStatus::Unsupported;std::optional<BitValue> value;std::string reason;};
inline IntegerResult evaluate_integer(ir::Opcode op,const std::vector<BitValue>& operands,Overflow overflow=Overflow::Wrap){
    using O=ir::Opcode;
    auto fault=[](IntegerStatus s,const char* why){return IntegerResult{s,{},why};};
    if(!valid_overflow(overflow))return fault(IntegerStatus::Unsupported,"unknown overflow policy");
    bool unary=op==O::Neg;
    if(operands.size()!=(unary?1:2))return fault(IntegerStatus::Unsupported,"integer operand count");
    for(auto v:operands)v.validate();
    auto a=operands[0],b=unary?a:operands[1];
    if(op!=O::Shl&&op!=O::Shr&&a.type()!=b.type())return fault(IntegerStatus::Unsupported,"incompatible integer operands");
    auto mask=BitValue::mask(a.width),sign=std::uint64_t{1}<<(a.width-1);
    auto value=[&](std::uint64_t bits){return IntegerResult{IntegerStatus::Value,BitValue::raw(bits,a.width,a.is_signed),{}};};
    auto boolean=[](bool result){return IntegerResult{IntegerStatus::Value,BitValue::raw(result,1),{}};};
    auto bad=[&](const char* why){return fault(overflow==Overflow::Trap?IntegerStatus::Trap:IntegerStatus::Undefined,why);};
    auto checked=[&](std::uint64_t bits,bool exceeds){
        if(!exceeds||overflow==Overflow::Wrap)return value(bits);
        if(overflow==Overflow::Mathematical)return fault(IntegerStatus::Unrepresentable,"mathematical result outside finite representation");
        return bad("integer overflow");
    };
    auto x=a.bits,y=b.bits;auto neg_a=a.negative(),neg_b=b.negative();
    auto negative_result=[&](std::uint64_t bits){return bool(bits&sign);};
    auto signed_limit=[&](bool negative){return negative?sign:sign-1;};
    switch(op){
    case O::Add:{
        auto r=(x+y)&mask;
        return checked(r,a.is_signed?(neg_a==neg_b&&negative_result(r)!=neg_a):x>mask-y);
    }
    case O::Sub:{
        auto r=(x-y)&mask;
        return checked(r,a.is_signed?(neg_a!=neg_b&&negative_result(r)!=neg_a):x<y);
    }
    case O::Mul:{
        auto ma=a.magnitude(),mb=b.magnitude();
        auto limit=a.is_signed?signed_limit(neg_a!=neg_b):mask;
        return checked(x*y,ma&&mb>limit/ma);
    }
    case O::Neg:return checked(-x,a.is_signed?x==sign:x!=0);
    case O::Div:case O::Mod:{
        if(!y)return bad("division or remainder by zero");
        auto ma=a.magnitude(),mb=b.magnitude(),q=ma/mb,r=ma%mb;
        bool qneg=neg_a!=neg_b;
        bool exceeds=a.is_signed&&q>signed_limit(qneg);
        return checked(op==O::Div?(qneg?-q:q):(neg_a?-r:r),exceeds);
    }
    case O::BitAnd:return value(x&y);
    case O::BitOr:return value(x|y);
    case O::BitXor:return value(x^y);
    case O::Shl:case O::Shr:{
        if(b.negative()||y>=a.width)return bad("shift count outside operand width");
        unsigned count=static_cast<unsigned>(y);
        if(op==O::Shr){
            auto r=x>>count;if(neg_a&&count)r|=mask&~(mask>>count);
            return value(r);
        }
        // Defined as multiplication by 2^count in the IR, even for signed
        // negative operands if representable. Source-language C UB is a
        // separate frontend obligation.
        auto limit=a.is_signed?signed_limit(neg_a):mask;
        return checked(x<<count,a.magnitude()>(limit>>count));
    }
    case O::Eq:return boolean(x==y);
    case O::Ne:return boolean(x!=y);
    case O::Lt:case O::Le:case O::Gt:case O::Ge:{
        bool lt=neg_a!=neg_b?neg_a:x<y;
        return boolean(op==O::Lt?lt:op==O::Le?lt||x==y:op==O::Gt?!lt&&x!=y:!lt);
    }
    default:return fault(IntegerStatus::Unsupported,"not an integer arithmetic opcode");
    }
}
}
