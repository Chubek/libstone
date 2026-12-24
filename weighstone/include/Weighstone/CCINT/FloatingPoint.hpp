#pragma once
#include "BitVector.hpp"
#include "Rational.hpp"
#include <optional>

namespace weighstone::ccint {
enum class FPRounding { nearest_even, toward_zero, toward_positive, toward_negative };
enum class FPClass { zero, subnormal, normal, infinity, nan };
struct FPFormat {
    unsigned exponent_bits,fraction_bits;
    static FPFormat binary16(){return {5,10};}
    static FPFormat binary32(){return {8,23};}
    static FPFormat binary64(){return {11,52};}
    static FPFormat binary128(){return {15,112};}
    void validate()const{
        if(exponent_bits<2||exponent_bits>15||fraction_bits<1||fraction_bits>1024)throw std::invalid_argument("unsupported binary float format");
    }
    unsigned width()const{validate();return 1+exponent_bits+fraction_bits;}
    int bias()const{validate();return (1<<(exponent_bits-1))-1;}
    int emin()const{return 1-bias();}
    int emax()const{return bias();}
    friend bool operator==(const FPFormat&,const FPFormat&)=default;
};
inline Rational scale_binary(Rational r,int power){
    const auto magnitude=power<0?-static_cast<long long>(power):static_cast<long long>(power);
    if(magnitude>1048576)throw std::length_error("binary scaling exponent budget");
    const auto factor=Rational(power_of_two(static_cast<unsigned>(magnitude)));
    return power>=0?r*factor:r/factor;
}
class FloatValue {
    FPFormat format_;
    BitVector bits_;
public:
    FloatValue(FPFormat f,BigInt bits):format_(f),bits_(f.width(),bits){
        if(bits<0||bits>=power_of_two(f.width()))throw std::invalid_argument("float encoding outside format");
    }
    const FPFormat& format()const{return format_;}
    const BitVector& bits()const{return bits_;}
    bool negative()const{return bits_.sign_bit();}
    unsigned exponent()const{
        const BigInt e=(bits_.unsigned_value()>>format_.fraction_bits)&(power_of_two(format_.exponent_bits)-1);
        return e.convert_to<unsigned>();
    }
    BigInt fraction()const{return bits_.unsigned_value()&(power_of_two(format_.fraction_bits)-1);}
    FPClass classify()const{
        auto e=exponent();auto f=fraction();
        if(e==(1u<<format_.exponent_bits)-1)return f==0?FPClass::infinity:FPClass::nan;
        if(e==0)return f==0?FPClass::zero:FPClass::subnormal;
        return FPClass::normal;
    }
    bool signaling_nan()const{return classify()==FPClass::nan&&!boost::multiprecision::bit_test(fraction(),format_.fraction_bits-1);}
    std::optional<Rational> exact()const{
        auto c=classify();if(c==FPClass::nan||c==FPClass::infinity)return {};
        if(c==FPClass::zero)return Rational{};
        BigInt sig=fraction();const int e=c==FPClass::normal?static_cast<int>(exponent())-format_.bias():format_.emin();
        if(c==FPClass::normal)sig+=power_of_two(format_.fraction_bits);
        if(negative())sig=-sig;
        return scale_binary(Rational(sig),e-static_cast<int>(format_.fraction_bits));
    }
    static FloatValue pack(FPFormat f,bool negative,unsigned exponent,BigInt fraction){
        f.validate();if(exponent>=(1u<<f.exponent_bits)||fraction<0||fraction>=power_of_two(f.fraction_bits))throw std::invalid_argument("invalid float fields");
        BigInt raw=(BigInt(exponent)<<f.fraction_bits)|fraction;if(negative)raw|=power_of_two(f.width()-1);return {f,raw};
    }
    static FloatValue zero(FPFormat f,bool negative=false){return pack(f,negative,0,0);}
    static FloatValue infinity(FPFormat f,bool negative=false){f.validate();return pack(f,negative,(1u<<f.exponent_bits)-1,0);}
    static FloatValue nan(FPFormat f){f.validate();return pack(f,false,(1u<<f.exponent_bits)-1,power_of_two(f.fraction_bits-1));}
    static FloatValue max_finite(FPFormat f,bool negative=false){f.validate();return pack(f,negative,(1u<<f.exponent_bits)-2,power_of_two(f.fraction_bits)-1);}
    FloatValue negate()const{return {format_,bits_.unsigned_value()^power_of_two(format_.width()-1)};}
};
struct FPFlags {bool invalid=false,divide_by_zero=false,overflow=false,underflow=false,inexact=false;};
struct FPResult {FloatValue value;FPFlags flags;};
inline FPResult fp_overflow(FPFormat f,bool negative,FPRounding rounding){
    bool infinity=rounding==FPRounding::nearest_even||(rounding==FPRounding::toward_positive&&!negative)||
                  (rounding==FPRounding::toward_negative&&negative);
    return {infinity?FloatValue::infinity(f,negative):FloatValue::max_finite(f,negative),{false,false,true,false,true}};
}
// Exact rational to IEEE-style binary interchange encoding. All rounding
// uses quotient/remainder; underflow uses tininess AFTER rounding.
inline FPResult round_float(FPFormat f,const Rational& input,FPRounding rounding=FPRounding::nearest_even,bool negative_zero=false){
    f.validate();if(input.num()==0)return {FloatValue::zero(f,negative_zero),{}};
    const bool negative=input.num()<0;const BigInt n=abs(input.num()),d=input.den();
    const auto nb=boost::multiprecision::msb(n),db=boost::multiprecision::msb(d);
    // Format exponents are small; avoid constructing powers for enormous
    // input magnitude. A deeply tiny value rounds to zero or one subnormal.
    long long difference=static_cast<long long>(nb)-static_cast<long long>(db);
    const int min_quantum=f.emin()-static_cast<int>(f.fraction_bits);
    if(difference>static_cast<long long>(f.emax())+2)return fp_overflow(f,negative,rounding);
    if(difference<static_cast<long long>(min_quantum)-2){
        bool away=(rounding==FPRounding::toward_positive&&!negative)||(rounding==FPRounding::toward_negative&&negative);
        return {FloatValue::pack(f,negative,0,away?BigInt(1):BigInt(0)),{false,false,false,true,true}};
    }
    int exponent=static_cast<int>(difference);
    if((exponent>=0&&n<d*power_of_two(static_cast<unsigned>(exponent)))||
       (exponent<0&&n*power_of_two(static_cast<unsigned>(-exponent))<d))--exponent;
    if(exponent>f.emax())return fp_overflow(f,negative,rounding);
    int effective=std::max(exponent,f.emin());const int quantum=effective-static_cast<int>(f.fraction_bits);
    BigInt numerator=n,denominator=d;
    if(quantum>=0)denominator*=power_of_two(static_cast<unsigned>(quantum));
    else numerator*=power_of_two(static_cast<unsigned>(-quantum));
    BigInt significand=numerator/denominator,remainder=numerator%denominator;
    const bool inexact=remainder!=0;bool increment=false;
    if(inexact)switch(rounding){
        case FPRounding::nearest_even:increment=2*remainder>denominator||(2*remainder==denominator&&significand%2!=0);break;
        case FPRounding::toward_zero:break;
        case FPRounding::toward_positive:increment=!negative;break;
        case FPRounding::toward_negative:increment=negative;break;
    }
    if(increment)++significand;
    const BigInt hidden=power_of_two(f.fraction_bits);
    if(significand>=2*hidden){significand/=2;++effective;}
    if(effective>f.emax())return fp_overflow(f,negative,rounding);
    if(significand<hidden)return {FloatValue::pack(f,negative,0,significand),{false,false,false,inexact,inexact}};
    return {FloatValue::pack(f,negative,static_cast<unsigned>(effective+f.bias()),significand-hidden),{false,false,false,false,inexact}};
}
enum class FPOp { add,sub,mul,div };
inline FPResult evaluate_float(FPOp op,const FloatValue& lhs,const FloatValue& rhs,FPRounding rounding=FPRounding::nearest_even){
    if(lhs.format()!=rhs.format())throw std::invalid_argument("float format mismatch");
    const auto f=lhs.format();auto b=op==FPOp::sub?rhs.negate():rhs;const auto a_class=lhs.classify(),b_class=b.classify();
    bool negative=lhs.negative()!=b.negative();
    const bool a_inf=a_class==FPClass::infinity,b_inf=b_class==FPClass::infinity,a_zero=a_class==FPClass::zero,b_zero=b_class==FPClass::zero;
    auto invalid=[&]{return FPResult{FloatValue::nan(f),{true,false,false,false,false}};};
    if(a_class==FPClass::nan||b_class==FPClass::nan)
        return {FloatValue::nan(f),{lhs.signaling_nan()||rhs.signaling_nan(),false,false,false,false}};
    if(op==FPOp::add||op==FPOp::sub){
        if(a_inf&&b_inf&&negative)return invalid();
        if(a_inf||b_inf)return {a_inf?lhs:b,{}};
        auto value=*lhs.exact()+*b.exact();
        bool negative_zero=a_zero&&b_zero&&!negative?lhs.negative():rounding==FPRounding::toward_negative;
        return round_float(f,value,rounding,negative_zero);
    }
    if(op==FPOp::mul){
        if((a_inf&&b_zero)||(b_inf&&a_zero))return invalid();
        if(a_inf||b_inf)return {FloatValue::infinity(f,negative),{}};
        return round_float(f,*lhs.exact()**b.exact(),rounding,negative);
    }
    if(op!=FPOp::div)throw std::invalid_argument("unsupported floating operation");
    if((a_inf&&b_inf)||(a_zero&&b_zero))return invalid();
    if(a_inf)return {FloatValue::infinity(f,negative),{}};
    if(b_inf)return {FloatValue::zero(f,negative),{}};
    if(b_zero)return {FloatValue::infinity(f,negative),{false,true,false,false,false}};
    return round_float(f,*lhs.exact()/ *b.exact(),rounding,negative);
}
inline FPResult convert_float(FPFormat target,const FloatValue& value,FPRounding rounding=FPRounding::nearest_even){
    if(value.classify()==FPClass::nan)return {FloatValue::nan(target),{value.signaling_nan(),false,false,false,false}};
    if(value.classify()==FPClass::infinity)return {FloatValue::infinity(target,value.negative()),{}};
    return round_float(target,*value.exact(),rounding,value.negative());
}
// Fused multiply-add: one rounding of the exact rational result (not
// rounded multiplication followed by rounded addition).
inline FPResult fused_multiply_add(const FloatValue&a,const FloatValue&b,const FloatValue&c,FPRounding rounding=FPRounding::nearest_even){
    if(a.format()!=b.format()||a.format()!=c.format())throw std::invalid_argument("float format mismatch");
    const auto f=a.format();const auto ac=a.classify(),bc=b.classify(),cc=c.classify();
    const bool product_negative=a.negative()!=b.negative();
    const bool invalid_product=(ac==FPClass::zero&&bc==FPClass::infinity)||(ac==FPClass::infinity&&bc==FPClass::zero);
    if(ac==FPClass::nan||bc==FPClass::nan||cc==FPClass::nan||invalid_product)
        return {FloatValue::nan(f),{invalid_product||a.signaling_nan()||b.signaling_nan()||c.signaling_nan(),false,false,false,false}};
    if(ac==FPClass::infinity||bc==FPClass::infinity){
        if(cc==FPClass::infinity&&c.negative()!=product_negative)return {FloatValue::nan(f),{true,false,false,false,false}};
        return {FloatValue::infinity(f,product_negative),{}};
    }
    if(cc==FPClass::infinity)return {c,{}};
    const auto product=*a.exact()**b.exact(),sum=product+*c.exact();
    const bool negative_zero=product.num()==0&&cc==FPClass::zero&&product_negative==c.negative()?product_negative:rounding==FPRounding::toward_negative;
    return round_float(f,sum,rounding,negative_zero);
}
inline std::optional<std::strong_ordering> compare_float(const FloatValue&a,const FloatValue&b){
    if(a.format()!=b.format())throw std::invalid_argument("float format mismatch");
    auto ac=a.classify(),bc=b.classify();
    if(ac==FPClass::nan||bc==FPClass::nan)return {};
    if(ac==FPClass::infinity&&bc==FPClass::infinity)return a.negative()==b.negative()?std::strong_ordering::equal:a.negative()?std::strong_ordering::less:std::strong_ordering::greater;
    if(ac==FPClass::infinity)return a.negative()?std::strong_ordering::less:std::strong_ordering::greater;
    if(bc==FPClass::infinity)return b.negative()?std::strong_ordering::greater:std::strong_ordering::less;
    return *a.exact()<=>*b.exact();
}
}
