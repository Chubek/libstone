#pragma once
#include "runtime.hpp"
#include "numeric.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <numeric>
#include <sstream>
#include <unordered_set>

namespace lazuli {
namespace core_detail {
using Args = std::vector<Value>;
using I = std::int64_t;
inline constexpr I imin = std::numeric_limits<I>::min(), imax = std::numeric_limits<I>::max();
inline constexpr std::size_t collection_limit = 1u << 20;
[[noreturn]] inline void error(std::string klass, std::string message) { throw Error(std::move(message),std::move(klass)); }
inline void args_arity(const Args& a,std::size_t lo,std::size_t hi) {
    if(a.size()<lo||a.size()>hi) error("ArgumentError","wrong number of arguments (given "+std::to_string(a.size())+", expected "+std::to_string(lo)+(lo==hi?"":".."+std::to_string(hi))+")");
}
inline void args_arity(const Args& a,std::size_t n){args_arity(a,n,n);}
inline void bound(std::size_t n){if(n>collection_limit)error("RangeError","collection size exceeds Lazuli limit");}
inline bool is(const Value& v,std::string_view k){return v.class_name()==k;}
inline bool nil(const Value& v){return is(v,"NilClass");}
inline bool number(const Value& v){return v.is_int()||v.is_float()||v.is_rational();}
inline I integer(const Value& v){
    if(!is(v,"Integer"))error("TypeError","no implicit conversion of "+v.class_name()+" into Integer");
    return v.as_int();
}
inline double real(const Value& v){
    if(!number(v))error("TypeError",v.class_name()+" can't be coerced into Numeric");
    return v.as_double();
}
inline const std::string& str(const Value& v){
    if(!is(v,"String"))error("TypeError","no implicit conversion of "+v.class_name()+" into String");
    return v.as_string();
}
inline std::string name(const Value& v) {
    if(!is(v,"String")&&!is(v,"Symbol"))error("TypeError","method name must be String or Symbol");
    return v.as_string();
}
inline std::size_t count(I v) {
    if(v<0)error("ArgumentError","negative size");
    if(static_cast<std::uint64_t>(v)>collection_limit)error("RangeError","collection size exceeds Lazuli limit");
    return static_cast<std::size_t>(v);
}
inline Value iv(I n){return Value(n);}
inline Value bv(bool b){return Value(b);}
inline Value fv(double n){return Value(n);}
inline Value sv(std::string s){return Value::string(std::move(s));}
inline Value av(Args a={}){return Value::array(std::move(a));}
inline Value zero(){return iv(0);}
inline I sized(std::size_t n){if(n>static_cast<std::uint64_t>(imax))error("RangeError","size is too large");return static_cast<I>(n);}
inline I add(I a,I b){if((b>0&&a>imax-b)||(b<0&&a<imin-b))error("RangeError","Integer overflow (limited to signed 64-bit in this tier)");return a+b;}
inline I sub(I a,I b){if((b<0&&a>imax+b)||(b>0&&a<imin+b))error("RangeError","Integer overflow (limited to signed 64-bit in this tier)");return a-b;}
inline I mul(I a,I b){
    if(a&&b&&((a>0)?(b>0?a>imax/b:b<imin/a):(b>0?a<imin/b:b<imax/a)))error("RangeError","Integer overflow (limited to signed 64-bit in this tier)");
    return a*b;
}
inline I neg(I a){if(a==imin)error("RangeError","Integer overflow");return -a;}
inline I abs_i(I a){return a<0?neg(a):a;}
inline I div_i(I a,I b){
    if(!b)error("ZeroDivisionError","divided by 0");
    if(a==imin&&b==-1)error("RangeError","Integer overflow");
    I q=a/b,r=a%b;
    if(r&&((r<0)!=(b<0)))--q;
    return q;
}
inline I mod_i(I a,I b){
    if(!b)error("ZeroDivisionError","divided by 0");
    if(a==imin&&b==-1)return 0;
    I r=a%b;
    if(r&&((r<0)!=(b<0)))r+=b;
    return r;
}
inline I rem_i(I a,I b){if(!b)error("ZeroDivisionError","divided by 0");return a==imin&&b==-1?0:a%b;}
inline I float_integer(double d){
    if(!std::isfinite(d)||d< -0x1p63||d>=0x1p63)error("FloatDomainError","float is outside supported Integer range");
    return static_cast<I>(d);
}
inline double modulo(double a,double b){
    if(b==0.0)error("ZeroDivisionError","divided by 0");
    double r=std::fmod(a,b);
    if(r!=0&&std::signbit(r)!=std::signbit(b))r+=b;
    return r;
}
inline BigInt truncate_big(double d){
    if(!std::isfinite(d))error("FloatDomainError","NaN or Infinity");
    if(d==0||std::abs(d)<1)return BigInt(0);
    int power=0;double frac=std::frexp(d,&power);
    auto mantissa=static_cast<I>(std::ldexp(frac,53));BigInt value(mantissa);
    if(power>=53)return value<<static_cast<std::size_t>(power-53);
    auto magnitude_value=value.abs()>>static_cast<std::size_t>(53-power);
    return d<0?-magnitude_value:magnitude_value;
}
inline Value bi(NativeContext& c,BigInt v){
    if(v.bit_length()>c.limits().max_integer_bits)error("RangeError","Integer exceeds configured bit limit");
    return Value::integer(std::move(v));
}
inline BigInt mul_big(NativeContext& c,const BigInt& a,const BigInt& b){
    auto cap=c.limits().max_integer_bits;if(!a.is_zero()&&!b.is_zero()&&(a.bit_length()>cap||b.bit_length()>cap||a.bit_length()-1>cap-b.bit_length()))error("RangeError","Integer multiplication exceeds configured bit limit");
    auto result=a*b;if(result.bit_length()>cap)error("RangeError","Integer exceeds configured bit limit");return result;
}
inline std::optional<int> cmp_num(const Value& a,const Value& b){
    if(!number(b))return std::nullopt;
    if(a.is_rational()||b.is_rational()){
        if(a.is_float()&&!std::isfinite(a.as_double())){auto d=a.as_double();return std::isnan(d)?std::nullopt:std::optional<int>(d>0?1:-1);}
        if(b.is_float()&&!std::isfinite(b.as_double())){auto d=b.as_double();return std::isnan(d)?std::nullopt:std::optional<int>(d>0?-1:1);}
        auto x=numeric_detail::exact(a),y=numeric_detail::exact(b);return compare(x.first*y.second,y.first*x.second);
    }
    if(a.is_int()&&b.is_int())return compare(a.as_bigint(),b.as_bigint());
    if(a.is_float()&&b.is_float()){
        auto x=a.as_double(),y=b.as_double();if(std::isnan(x)||std::isnan(y))return std::nullopt;
        return x<y?-1:x>y?1:0;
    }
    bool rev=a.is_float();auto i=(rev?b:a).as_bigint();double f=(rev?a:b).as_double();
    if(std::isnan(f))return std::nullopt;
    int r=0;
    if(std::isinf(f))r=f>0?-1:1;
    else {auto j=truncate_big(f);r=compare(i,j);if(!r&&f!=std::trunc(f))r=f>0?-1:1;}
    return rev?-r:r;
}
inline bool eq(const Value& a,const Value& b){if(number(a)&&number(b)){auto r=cmp_num(a,b);return r&&!*r;}return a.equal(b);}
inline bool eql(const Value& a,const Value& b){return a.class_name()==b.class_name()&&eq(a,b);}
inline int compare(NativeContext& c,const Value& a,const Value& b){
    auto r=c.invoke(a,"<=>",{b},Value{});
    if(nil(r))error("ArgumentError","comparison of "+a.class_name()+" with "+b.class_name()+" failed");
    auto i=integer(r);return i<0?-1:i>0?1:0;
}
inline std::uint64_t magnitude(I n){return n<0?std::uint64_t(-(n+1))+1:static_cast<std::uint64_t>(n);}
inline std::string radix(I n,I base=10){
    if(base<2||base>36)error("ArgumentError","invalid radix");
    auto u=magnitude(n);static constexpr char digits[]="0123456789abcdefghijklmnopqrstuvwxyz";std::string r;
    do{r.push_back(digits[u%static_cast<unsigned>(base)]);u/=static_cast<unsigned>(base);}while(u);
    if(n<0)r.push_back('-');std::reverse(r.begin(),r.end());return r;
}
inline bool space(unsigned char c){return c==9||c==10||c==11||c==12||c==13||c==32;}
inline int digit(unsigned char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='z')return c-'a'+10;if(c>='A'&&c<='Z')return c-'A'+10;return -1;}
inline Value parse_int(NativeContext& c,std::string_view s,I base,bool strict){
    if(base!=0&&(base<2||base>36))error("ArgumentError","invalid radix");
    std::size_t p=0;while(p<s.size()&&space(s[p]))++p;bool negative=false;
    if(p<s.size()&&(s[p]=='+'||s[p]=='-'))negative=s[p++]=='-';
    if(p+1<s.size()&&s[p]=='0'){
        int prefix=s[p+1]=='x'||s[p+1]=='X'?16:s[p+1]=='b'||s[p+1]=='B'?2:s[p+1]=='o'||s[p+1]=='O'?8:s[p+1]=='d'||s[p+1]=='D'?10:0;
        if(prefix&&(base==0||base==prefix)){base=prefix;p+=2;}else if(base==0)base=8;
    }
    if(base==0)base=10;
    std::string digits;bool prev=false;
    while(p<s.size()){
        int d=digit(s[p]);
        if(d>=0&&d<base){if(!digits.empty()||d!=0)digits.push_back(s[p]);++p;prev=true;if(digits.size()>c.limits().max_integer_bits+1)error("RangeError","Integer exceeds configured bit limit");continue;}
        if(s[p]=='_'&&prev&&p+1<s.size()&&digit(s[p+1])>=0&&digit(s[p+1])<base){++p;prev=false;continue;}break;
    }
    if(strict){while(p<s.size()&&space(s[p]))++p;if(!prev||p!=s.size())error("ArgumentError","invalid value for Integer()");}
    if(digits.empty())return zero();BigInt value(digits,static_cast<unsigned>(base));return bi(c,negative?-value:value);
}
inline double parse_float(std::string_view s,bool strict){
    std::size_t p=0;while(p<s.size()&&space(s[p]))++p;std::string tmp;
    if(p<s.size()&&(s[p]=='+'||s[p]=='-'))tmp+=s[p++];
    auto read_digits=[&](){bool got=false;while(p<s.size()){if(s[p]>='0'&&s[p]<='9'){tmp+=s[p++];got=true;}
        else if(s[p]=='_'&&got&&p+1<s.size()&&s[p+1]>='0'&&s[p+1]<='9')++p;else break;}return got;};
    bool got=read_digits();if(p<s.size()&&s[p]=='.'){tmp+=s[p++];got=read_digits()||got;}
    if(got&&p<s.size()&&(s[p]=='e'||s[p]=='E')){auto before=p,size=tmp.size();tmp+=s[p++];if(p<s.size()&&(s[p]=='+'||s[p]=='-'))tmp+=s[p++];if(!read_digits()){p=before;tmp.resize(size);}}
    if(strict){while(p<s.size()&&space(s[p]))++p;if(!got||p!=s.size())error("ArgumentError","invalid value for Float()");}
    if(!got)return 0.0;
    std::istringstream in(tmp);in.imbue(std::locale::classic());double d=0;in>>d;if(in.fail())error("RangeError","Float conversion out of range");return d;
}
// UTF-8 is Lazuli's supported character encoding. Byte operations do not decode.
inline std::vector<std::size_t> offsets(std::string_view s){
    std::vector<std::size_t> result;
    for(std::size_t p=0;p<s.size();){
        result.push_back(p);unsigned char first=s[p];std::size_t len=0;std::uint32_t cp=0;
        if(first<0x80){len=1;cp=first;}else if(first>=0xc2&&first<=0xdf){len=2;cp=first&31;}else if(first>=0xe0&&first<=0xef){len=3;cp=first&15;}else if(first>=0xf0&&first<=0xf4){len=4;cp=first&7;}
        if(!len||len>s.size()-p)error("ArgumentError","invalid byte sequence in UTF-8");
        for(std::size_t k=1;k<len;++k){unsigned char b=s[p+k];if((b&0xc0)!=0x80)error("ArgumentError","invalid byte sequence in UTF-8");cp=(cp<<6)|(b&63);}
        if((len==3&&cp<0x800)||(len==4&&cp<0x10000)||(cp>=0xd800&&cp<=0xdfff)||cp>0x10ffff)error("ArgumentError","invalid byte sequence in UTF-8");
        p+=len;bound(result.size());
    }
    result.push_back(s.size());return result;
}
inline std::uint32_t codepoint(std::string_view s){if(s.empty())error("ArgumentError","empty string");auto f=static_cast<unsigned char>(s[0]);if(f<128)return f;
    std::uint32_t cp=f&(f<224?31:f<240?15:7);for(std::size_t i=1;i<s.size();++i)cp=(cp<<6)|(static_cast<unsigned char>(s[i])&63);return cp;}
inline std::string utf8(I n){
    if(n<0||n>0x10ffff||(n>=0xd800&&n<=0xdfff))error("RangeError","invalid codepoint");
    std::string s;auto c=[&](I x){s.push_back(static_cast<char>(x));};
    if(n<0x80)c(n);else if(n<0x800){c(0xc0|(n>>6));c(0x80|(n&63));}
    else if(n<0x10000){c(0xe0|(n>>12));c(0x80|((n>>6)&63));c(0x80|(n&63));}
    else {c(0xf0|(n>>18));c(0x80|((n>>12)&63));c(0x80|((n>>6)&63));c(0x80|(n&63));}return s;
}
inline std::optional<std::size_t> index(I i,std::size_t n,bool end=false){
    if(i<0){if(magnitude(i)>n)return std::nullopt;i+=sized(n);}
    auto u=static_cast<std::uint64_t>(i);if(u>n||(!end&&u==n))return std::nullopt;return static_cast<std::size_t>(u);
}
inline bool contains(const Args& values,const Value& v){return std::any_of(values.begin(),values.end(),[&](const Value& x){return eq(x,v);});}
inline void require_block(const Value& b){if(nil(b))error("NotImplementedError","Enumerator return without a block is not implemented");}
inline Value yielded(NativeContext& c,const Value& block,Args args){c.tick();require_block(block);return c.yield(block,args);}
inline void append_checked(std::string& s,std::string_view x){bound(x.size());if(s.size()>collection_limit-x.size())error("RangeError","string exceeds Lazuli limit");s+=x;}
} // namespace core_detail
namespace core_detail {
inline void methods(Registry& r,std::string_view cls,std::initializer_list<std::string_view> names,NativeFunction f){for(auto name:names)r.method(std::string(cls),std::string(name),f);}
inline void globals(Registry& r,std::initializer_list<std::string_view> names,NativeFunction f){for(auto name:names)r.global(std::string(name),f);}
inline void mutable_object(const Value& s){if(s.frozen())error("FrozenError","can't modify frozen "+s.class_name());}
inline void bounded(NativeContext& c,std::size_t n){bound(n);if(n>c.limits().max_collection)error("RangeError","collection exceeds configured limit");}
inline Value numeric_binary(std::string_view op,NativeContext& c,const Value& a,const Args& args){
    args_arity(args,1);const auto& b=args[0];
    if(b.is_complex()&&(op=="+"||op=="-"||op=="*"||op=="/"))return numeric_detail::complex_op(c,a,op,b);
    if(b.is_rational()&&(op=="+"||op=="-"||op=="*"||op=="/"))return numeric_detail::real_op(c,a,op,b);
    if(!number(b))error("TypeError",b.class_name()+" can't be coerced into "+a.class_name());
    if(a.is_int()&&b.is_int()){
        auto x=a.as_bigint(),y=b.as_bigint();
        if(op=="+")return bi(c,x+y);
        if(op=="-")return bi(c,x-y);
        if(op=="*")return bi(c,mul_big(c,x,y));
        if(op=="/"||op=="div"||op=="%"||op=="modulo"||op=="remainder"||op=="divmod"){
            if(y.is_zero())error("ZeroDivisionError","divided by 0");
            auto qr=divmod(x,y);
            if(op=="/"||op=="div")return bi(c,qr.first);
            if(op=="%"||op=="modulo")return bi(c,qr.second);
            if(op=="remainder"){if(!qr.second.is_zero()&&qr.second.sign()!=x.sign())qr.second-=y;return bi(c,qr.second);}
            return av({bi(c,qr.first),bi(c,qr.second)});
        }
        if(op=="**"){
            bool inverse=y.sign()<0;if(inverse)y=-y;
            auto finish=[&](BigInt result){return inverse?numeric_detail::rational(c,BigInt(1),result):bi(c,result);};
            if(x==BigInt(1))return finish(BigInt(1));if(x==BigInt(-1))return finish(BigInt(y.test_bit(0)?-1:1));if(x.is_zero())return finish(BigInt(y.is_zero()?1:0));
            if(y>BigInt(static_cast<I>(c.limits().max_integer_bits)))error("RangeError","Integer exponent exceeds configured limit");
            auto exponent=y.to_int64();BigInt result(1);
            while(exponent){c.tick();if(exponent&1)result=mul_big(c,result,x);exponent>>=1;if(exponent)x=mul_big(c,x,x);}
            return finish(result);
        }
    }
    double x=real(a),y=real(b);
    if(op=="+")return fv(x+y);
    if(op=="-")return fv(x-y);
    if(op=="*")return fv(x*y);
    if(op=="/"||op=="fdiv")return fv(x/y);
    if(op=="**"){
        if(x<0&&std::isfinite(y)&&y!=std::trunc(y))error("NotImplementedError","complex exponent result requires Complex");
        return fv(std::pow(x,y));
    }
    if(op=="%"||op=="modulo")return fv(modulo(x,y));
    if(op=="remainder"){if(y==0)error("ZeroDivisionError","divided by 0");return fv(std::fmod(x,y));}
    if(op=="div"||op=="divmod"){
        if(y==0)error("ZeroDivisionError","divided by 0");auto q=bi(c,truncate_big(std::floor(x/y)));
        if(op=="div")return q;return av({q,fv(modulo(x,y))});
    }
    error("NotImplementedError","numeric operator not implemented");
}
inline Value numeric_cmp(std::string_view op,const Value& a,const Args& args){
    args_arity(args,1);auto r=cmp_num(a,args[0]);if(op=="<=>")return r?iv(*r):Value{};
    if(op=="=="||op=="===")return bv(args[0].is_complex()?a.equal(args[0]):r&&!*r);
    if(op=="!=")return bv(args[0].is_complex()?!a.equal(args[0]):!r||*r);
    if(op=="eql?")return bv(a.class_name()==args[0].class_name()&&r&&!*r);
    if(!number(args[0]))error("ArgumentError","comparison with "+args[0].class_name()+" failed");
    if(!r)return bv(false);
    if(op=="<")return bv(*r<0);if(op=="<=")return bv(*r<=0);if(op==">")return bv(*r>0);return bv(*r>=0);
}
inline Value rounded(std::string_view op,NativeContext& c,const Value& a,const Args& args){
    args_arity(args,0,1);I n=args.empty()?0:integer(args[0]);
    if(n<-308||n>308)error("RangeError","rounding precision exceeds supported range");
    auto apply=[&](double v){if(op=="floor")return std::floor(v);if(op=="ceil")return std::ceil(v);if(op=="truncate")return std::trunc(v);return std::round(v);};
    if(a.is_int()){
        auto x=a.as_bigint();if(n>=0)return a;
        BigInt m(1);for(I i=0;i>n;--i){c.tick();m=mul_big(c,m,BigInt(10));}
        auto [q,rem]=divmod(x,m); // q=floor, rem>=0
        if(!rem.is_zero()){
            if(op=="ceil"||(op=="truncate"&&x.sign()<0))q+=BigInt(1);
            else if(op=="round"){auto twice=rem*BigInt(2);if(twice>m||(twice==m&&x.sign()>0))q+=BigInt(1);}
        }
        return bi(c,mul_big(c,q,m));
    }
    double x=a.as_double();if(n==0)return bi(c,truncate_big(apply(x)));
    if(n>0){if(!std::isfinite(x))return a;double f=std::pow(10.0,static_cast<double>(n));if(std::abs(x)>std::numeric_limits<double>::max()/f)return a;return fv(apply(x*f)/f);}
    double f=std::pow(10.0,static_cast<double>(-n));return bi(c,truncate_big(apply(x/f)*f));
}
inline void install_numeric(Registry& r){
    for(auto cls:{"Integer","Float"}){
        for(auto op:{"+","-","*","/","%","modulo","**","div","divmod","fdiv","remainder"})
            r.method(cls,op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){return numeric_binary(op,c,a,x);});
        for(auto op:{"<=>","==","===","!=","eql?","<","<=",">",">="})
            r.method(cls,op,[op](NativeContext&,const Value& a,const Args& x,const Value&){return numeric_cmp(op,a,x);});
        for(auto op:{"floor","ceil","truncate","round"})
            r.method(cls,op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){return rounded(op,c,a,x);});
        methods(r,cls,{"+@"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a;});
        methods(r,cls,{"-@"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return a.is_int()?bi(c,-a.as_bigint()):fv(-a.as_double());});
        methods(r,cls,{"abs","magnitude"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return a.is_int()?bi(c,a.as_bigint().abs()):fv(std::abs(a.as_double()));});
        methods(r,cls,{"zero?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.is_int()?a.as_bigint().sign()==0:real(a)==0);});
        methods(r,cls,{"positive?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.is_int()?a.as_bigint().sign()>0:real(a)>0);});
        methods(r,cls,{"negative?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.is_int()?a.as_bigint().sign()<0:real(a)<0);});
        methods(r,cls,{"nonzero?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return (a.is_int()?a.as_bigint().is_zero():real(a)==0)?Value{}:a;});
        methods(r,cls,{"to_i","to_int"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return a.is_int()?a:bi(c,truncate_big(a.as_double()));});
        methods(r,cls,{"to_f"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return fv(real(a));});
        methods(r,cls,{"finite?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.is_int()||std::isfinite(real(a)));});
        methods(r,cls,{"infinite?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);if(a.is_int())return Value{};auto d=real(a);return std::isinf(d)?iv(d<0?-1:1):Value{};});
        methods(r,cls,{"integer?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(is(a,"Integer"));});
        methods(r,cls,{"clamp"},[](NativeContext& c,const Value& a,const Args& x,const Value&){
            args_arity(x,1,2);Value lo,hi;if(x.size()==1){if(!x[0].is_range()||x[0].ptr()->exclusive)error("ArgumentError","clamp expects inclusive Range or two bounds");lo=x[0].ptr()->first;hi=x[0].ptr()->last;}else{lo=x[0];hi=x[1];}
            if(!nil(lo)&&!nil(hi)&&compare(c,lo,hi)>0)error("ArgumentError","min argument must be smaller than max argument");
            if(!nil(lo)&&compare(c,a,lo)<0)return lo;if(!nil(hi)&&compare(c,a,hi)>0)return hi;return a;});
    }
    methods(r,"Integer",{"to_s","inspect"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0,1);auto base=x.empty()?10:integer(x[0]);if(base<2||base>36)error("ArgumentError","invalid radix");return sv(a.as_bigint().to_string(static_cast<unsigned>(base)));});
    methods(r,"Float",{"to_s","inspect"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.to_s());});
    methods(r,"Float",{"nan?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(std::isnan(a.as_double()));});
    methods(r,"Integer",{"succ","next"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return bi(c,a.as_bigint()+BigInt(1));});
    methods(r,"Integer",{"pred"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return bi(c,a.as_bigint()-BigInt(1));});
    methods(r,"Integer",{"even?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(!a.as_bigint().test_bit(0));});
    methods(r,"Integer",{"odd?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.as_bigint().test_bit(0));});
    methods(r,"Integer",{"ord"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a;});
    methods(r,"Integer",{"chr"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0,1);if(x.empty()&&a.as_int()>255)error("RangeError","out of char range");if(!x.empty()&&str(x[0])!="UTF-8")error("NotImplementedError","only UTF-8 chr encoding implemented");if(x.empty()&&a.as_int()>=128&&a.as_int()<=255)return sv(std::string(1,static_cast<char>(a.as_int())));return sv(utf8(a.as_int()));});
    methods(r,"Integer",{"~","~@"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return bi(c,-a.as_bigint()-BigInt(1));});
    for(auto op:{"&","|","^","<<",">>","[]","allbits?","anybits?","nobits?"})
        r.method("Integer",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){
            args_arity(x,1);if(!x[0].is_int())error("TypeError","bitwise operand must be Integer");
            auto n=a.as_bigint(),m=x[0].as_bigint();std::string_view o=op;
            if(o=="[]"){
                if(m.sign()<0)return zero();auto bits=n.bit_length();
                if(m>BigInt(static_cast<I>(bits)))return iv(n.sign()<0?1:0);
                auto i=static_cast<std::size_t>(m.to_int64());auto complement=-n-BigInt(1);
                return iv(n.sign()<0?!complement.test_bit(i):n.test_bit(i));
            }
            if(o=="<<"||o==">>"){
                bool left=o=="<<";if(m.sign()<0){left=!left;m=-m;}
                auto cap=c.limits().max_integer_bits;
                if(m>BigInt(static_cast<I>(cap))){if(left&&!n.is_zero())error("RangeError","shift exceeds configured bit limit");return iv(!left&&n.sign()<0?-1:0);}
                auto k=static_cast<std::size_t>(m.to_int64());
                if(left&&!n.is_zero()&&(n.bit_length()>cap||k>cap-n.bit_length()))error("RangeError","shift exceeds configured bit limit");
                return bi(c,left?n<<k:n>>k);
            }
            auto width=std::max(n.bit_length(),m.bit_length())+1;
            if(width>c.limits().max_integer_bits+1)error("RangeError","bitwise operation exceeds configured bit limit");
            auto power=BigInt(1)<<width;auto u=n.sign()<0?power+n:n;auto v=m.sign()<0?power+m:m;
            std::string binary(width,'0');bool same=true,any=false;
            for(std::size_t i=0;i<width;++i){
                if(i%64==0)c.tick();auto nb=u.test_bit(i),mb=v.test_bit(i);bool bit=o=="|"?nb||mb:o=="^"?nb!=mb:nb&&mb;
                binary[width-1-i]=bit?'1':'0';same=same&&(bit==mb);any=any||bit;
            }
            if(o=="allbits?")return bv(same);if(o=="anybits?")return bv(any);if(o=="nobits?")return bv(!any);
            auto result=BigInt(binary,2);if(binary.front()=='1')result-=power;return bi(c,result);
        });
    methods(r,"Integer",{"bit_length"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto n=a.as_bigint();return iv(sized((n.sign()<0?-n-BigInt(1):n).bit_length()));});
    methods(r,"Integer",{"digits"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);auto n=a.as_bigint();auto base=x.empty()?BigInt(10):x[0].as_bigint();if(n.sign()<0)error("Math::DomainError","out of domain");if(base<BigInt(2))error("ArgumentError","invalid radix");Args out;do{c.tick();auto qr=divmod(n,base);out.push_back(bi(c,qr.second));bounded(c,out.size());n=std::move(qr.first);}while(!n.is_zero());return av(out);});
    for(auto op:{"gcd","lcm","gcdlcm"})r.method("Integer",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){
        args_arity(x,1);auto n=a.as_bigint().abs(),m=x[0].as_bigint().abs(),u=n,v=m;
        while(!v.is_zero()){c.tick();auto rem=u%v;u=std::move(v);v=std::move(rem);}
        auto gval=bi(c,u);if(std::string_view(op)=="gcd")return gval;
        auto lv=u.is_zero()?zero():bi(c,mul_big(c,n/u,m));return std::string_view(op)=="lcm"?lv:av({gval,lv});
    });
    methods(r,"Integer",{"times"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);require_block(b);for(BigInt i(0),last=a.as_bigint();i<last;i+=BigInt(1))yielded(c,b,{bi(c,i)});return a;});
    methods(r,"Integer",{"upto"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1);require_block(b);auto z=x[0].as_bigint();for(auto i=a.as_bigint();i<=z;i+=BigInt(1))yielded(c,b,{bi(c,i)});return a;});
    methods(r,"Integer",{"downto"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1);require_block(b);auto z=x[0].as_bigint();for(auto i=a.as_bigint();i>=z;i-=BigInt(1))yielded(c,b,{bi(c,i)});return a;});
    methods(r,"Integer",{"step"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1,2);require_block(b);auto z=x[0].as_bigint(),step=x.size()==2?x[1].as_bigint():BigInt(1);if(step.is_zero())error("ArgumentError","step can't be 0");for(auto i=a.as_bigint();step.sign()>0?i<=z:i>=z;i+=step){yielded(c,b,{bi(c,i)});}return a;});
    for(auto [n,v]:std::initializer_list<std::pair<const char*,double>>{{"Float::INFINITY",std::numeric_limits<double>::infinity()},{"Float::NAN",std::numeric_limits<double>::quiet_NaN()},{"Float::MAX",std::numeric_limits<double>::max()},{"Float::MIN",std::numeric_limits<double>::min()},{"Float::EPSILON",std::numeric_limits<double>::epsilon()}})
        r.constant(n,fv(v));
}
} // namespace core_detail
namespace core_detail {
inline std::optional<std::pair<std::size_t,std::size_t>> slice_bounds(const Args& a,std::size_t n,bool scalar_ok){
    args_arity(a,1,2);
    if(a.size()==1&&a[0].is_range()){
        auto o=a[0].ptr();
        auto start=nil(o->first)?std::optional<std::size_t>(0):index(integer(o->first),n,true);
        if(!start)return std::nullopt;
        I stop=nil(o->last)?sized(n):integer(o->last);
        if(!nil(o->last)&&stop<0){if(magnitude(stop)>n)stop=-1;else stop+=sized(n);}
        if(!nil(o->last)&&!o->exclusive&&stop<imax)++stop;
        auto end=stop<=0?0:std::min(n,static_cast<std::size_t>(stop));
        return std::pair{*start,end<*start?std::size_t(0):end-*start};
    }
    auto pos=index(integer(a[0]),n,a.size()==2||!scalar_ok);
    if(!pos)return std::nullopt;
    if(a.size()==1)return std::pair{*pos,*pos<n?std::size_t(1):std::size_t(0)};
    I length=integer(a[1]);if(length<0)return std::nullopt;
    return std::pair{*pos,std::min(static_cast<std::size_t>(length),n-*pos)};
}
inline std::string case_ascii(std::string s,std::string_view op){
    if(std::any_of(s.begin(),s.end(),[](unsigned char c){return c>=128;}))error("NotImplementedError","Unicode case mapping not implemented");
    for(std::size_t i=0;i<s.size();++i){auto& ch=s[i];bool upper=ch>='A'&&ch<='Z',lower=ch>='a'&&ch<='z';
        if(op=="upcase"||(op=="capitalize"&&i==0)||(op=="swapcase"&&lower)){if(lower)ch=static_cast<char>(ch-'a'+'A');}
        else if(op=="downcase"||op=="capitalize"||(op=="swapcase"&&upper)){if(upper)ch=static_cast<char>(ch-'A'+'a');}}
    return s;
}
inline std::string trim(std::string s,std::string_view op){
    std::size_t first=0,last=s.size();auto ws=[](unsigned char c){return c==0||space(c);};
    if(op!="rstrip")while(first<last&&ws(s[first]))++first;
    if(op!="lstrip")while(last>first&&ws(s[last-1]))--last;
    return s.substr(first,last-first);
}
inline std::string chomp(std::string s,std::string_view sep){
    if(sep.empty()){
        while(!s.empty()&&s.back()=='\n'){s.pop_back();if(!s.empty()&&s.back()=='\r')s.pop_back();}return s;
    }
    if(sep=="\n"){if(!s.empty()&&s.back()=='\n')s.pop_back();if(!s.empty()&&s.back()=='\r')s.pop_back();}
    else if(s.size()>=sep.size()&&std::string_view(s).substr(s.size()-sep.size())==sep)s.resize(s.size()-sep.size());
    return s;
}
inline bool starts(std::string_view s,std::string_view prefix){return s.size()>=prefix.size()&&s.substr(0,prefix.size())==prefix;}
inline bool ends(std::string_view s,std::string_view suffix){return s.size()>=suffix.size()&&s.substr(s.size()-suffix.size())==suffix;}
inline std::string repeat_string(NativeContext& c,std::string_view s,I n){
    auto k=count(n);if(k&&s.size()>collection_limit/k)error("RangeError","string exceeds Lazuli limit");bounded(c,s.size()*k);
    std::string out;out.reserve(s.size()*k);for(std::size_t i=0;i<k;++i){c.tick();out+=s;}return out;
}
inline Args split_string(NativeContext& c,std::string_view s,std::string_view separator,I limit){
    auto chars=offsets(s);(void)offsets(separator);Args out;if(s.empty())return out;
    auto push=[&](std::string_view v){c.tick();bounded(c,out.size()+1);out.push_back(sv(std::string(v)));};
    if(limit==1){push(s);return out;}
    auto maxed=[&](){return limit>0&&out.size()>=static_cast<std::size_t>(limit-1);};
    if(separator==" "){
        std::size_t p=0;while(p<s.size()&&space(s[p]))++p;if(p==s.size())return out;
        while(p<s.size()){
            if(maxed()){push(s.substr(p));return out;}auto end=p;while(end<s.size()&&!space(s[end]))++end;push(s.substr(p,end-p));
            p=end;while(p<s.size()&&space(s[p]))++p;
            if(p==s.size()&&end<p&&limit!=0)push("");
        }
    }else if(separator.empty()){
        for(std::size_t i=0;i+1<chars.size();++i){if(maxed()){push(s.substr(chars[i]));return out;}push(s.substr(chars[i],chars[i+1]-chars[i]));}
        if(limit!=0)push("");
    }else{
        std::size_t p=0;while(p<=s.size()){if(maxed()){push(s.substr(p));return out;}auto found=s.find(separator,p);if(found==std::string_view::npos){push(s.substr(p));break;}push(s.substr(p,found-p));p=found+separator.size();}
    }
    if(limit==0)while(!out.empty()&&out.back().as_string().empty())out.pop_back();return out;
}
inline std::string expand_replacement(std::string_view r,std::string_view source,std::size_t p,std::size_t len){
    std::string out;for(std::size_t i=0;i<r.size();++i){if(r[i]!='\\'||i+1>=r.size()){out+=r[i];continue;}
        char ch=r[++i];if(ch=='&'||ch=='0')append_checked(out,source.substr(p,len));else if(ch=='`')append_checked(out,source.substr(0,p));else if(ch=='\'')append_checked(out,source.substr(p+len));else if(ch=='\\')out+='\\';else if(ch>='1'&&ch<='9'){}else{out+='\\';out+=ch;}}
    return out;
}
inline std::string substitute(NativeContext& c,std::string_view source,std::string_view pattern,const Value& replacement,const Value& b,bool all){
    std::string out;std::size_t p=0;auto off=offsets(source);std::size_t next_char=0;
    while(p<=source.size()){
        c.tick();auto at=source.find(pattern,p);if(at==std::string_view::npos){append_checked(out,source.substr(p));return out;}
        append_checked(out,source.substr(p,at-p));
        if(!nil(b)){auto v=yielded(c,b,{sv(std::string(pattern))});append_checked(out,v.to_s());}
        else append_checked(out,expand_replacement(str(replacement),source,at,pattern.size()));
        p=at+pattern.size();
        if(!all){append_checked(out,source.substr(p));return out;}
        if(pattern.empty()){
            if(p==source.size())return out;while(next_char<off.size()&&off[next_char]<=p)++next_char;
            auto newp=off[next_char];append_checked(out,source.substr(p,newp-p));p=newp;
        }
    }return out;
}
namespace regex_detail {inline Args split_regex(NativeContext&,std::string_view,const Value&,I); inline std::string substitute_regex(NativeContext&,std::string_view,const Value&,const Value&,const Value&,bool,bool&);}
inline std::vector<std::uint32_t> cp_values(std::string_view s){auto off=offsets(s);std::vector<std::uint32_t> out;for(std::size_t i=0;i+1<off.size();++i)out.push_back(codepoint(s.substr(off[i],off[i+1]-off[i])));return out;}
inline std::string string_succ(std::string s){
    if(s.empty())return s;
    auto kind=[](unsigned char ch){return ch>='0'&&ch<='9'?1:ch>='a'&&ch<='z'?2:ch>='A'&&ch<='Z'?3:0;};
    if(std::any_of(s.begin(),s.end(),[](unsigned char ch){return ch>=128;})){
        auto cps=cp_values(s);if(cps.empty())return s;
        auto last=cps.back();if(last>=0x10ffff||last==0xd7ff)error("NotImplementedError","Unicode successor boundary unsupported");
        auto off=offsets(s);s.resize(off[off.size()-2]);s+=utf8(last+1);return s;
    }
    std::size_t p=s.size();while(p>0&&!kind(s[p-1]))--p;
    if(!p){
        auto last=static_cast<unsigned char>(s.back());if(last<127){++s.back();return s;}
        s.pop_back();s+=utf8(128);return s;
    }
    int carry=kind(s[p-1]);std::size_t insert=p-1;
    while(p>0){
        auto i=p-1;auto k=kind(s[i]);
        if(!k){auto q=i;while(q>0&&!kind(s[q-1]))--q;if(!q||kind(s[q-1])!=carry)break;p=q;continue;}
        if((k==1&&s[i]<'9')||(k==2&&s[i]<'z')||(k==3&&s[i]<'Z')){++s[i];return s;}
        carry=k;insert=i;s[i]=k==1?'0':k==2?'a':'A';p=i;
    }
    s.insert(insert,1,carry==1?'1':carry==2?'a':'A');return s;
}
struct CharSet {std::vector<std::uint32_t> chars;bool complement{};bool has(std::uint32_t cp)const{return (std::find(chars.begin(),chars.end(),cp)!=chars.end())!=complement;}};
inline CharSet charset(NativeContext& c,std::string_view text,bool complement_ok=true){
    auto cps=cp_values(text);CharSet set;std::size_t p=0;
    if(complement_ok&&cps.size()>1&&cps.front()=='^'){set.complement=true;++p;}
    auto take=[&](){auto ch=cps[p++];if(ch=='\\'&&p<cps.size())ch=cps[p++];return ch;};
    while(p<cps.size()){
        auto first=take();if(p+1<cps.size()&&cps[p]=='-'){++p;auto last=take();if(last<first)error("ArgumentError","invalid character range");
            for(auto cp=first;;++cp){c.tick();bounded(c,set.chars.size()+1);set.chars.push_back(cp);if(cp==last)break;}}
        else set.chars.push_back(first);
    }return set;
}
inline void install_string_extra(Registry& r){
    methods(r,"String",{"succ","next"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(string_succ(str(a)));});
    methods(r,"String",{"succ!","next!"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);a.mutable_string()=string_succ(str(a));return a;});
    for(auto op:{"casecmp","casecmp?"})r.method("String",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);if(!x[0].is_string())return Value{};auto l=case_ascii(str(a),"downcase"),rhs=case_ascii(str(x[0]),"downcase");auto cmp=l.compare(rhs);return std::string_view(op)=="casecmp?"?bv(cmp==0):iv(cmp<0?-1:cmp>0?1:0);});
    for(auto op:{"count","delete","delete!","squeeze","squeeze!"})r.method("String",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){std::string_view o=op;bool squeeze=starts(o,"squeeze"),counting=o=="count",mut=ends(o,"!");if(!squeeze&&x.empty())error("ArgumentError","character set required");if(mut)mutable_object(a);
        std::vector<CharSet> sets;for(auto& v:x)sets.push_back(charset(c,str(v)));auto cps=cp_values(str(a));std::string out;I n=0;std::optional<std::uint32_t> prev;
        for(auto ch:cps){c.tick();bool match=true;for(auto& set:sets)match=match&&set.has(ch);if(match)++n;
            if(counting)continue;if(!squeeze&&match)continue;if(squeeze&&match&&prev&&*prev==ch)continue;out+=utf8(ch);prev=ch;}
        if(counting)return iv(n);if(!mut)return sv(out);if(out==str(a))return Value{};a.mutable_string()=std::move(out);return a;});
    for(auto op:{"tr","tr!","tr_s","tr_s!"})r.method("String",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,2);std::string_view o=op;bool mut=ends(o,"!"),squeeze=starts(o,"tr_s");if(mut)mutable_object(a);auto from=charset(c,str(x[0])),to=charset(c,str(x[1]),false);auto cps=cp_values(str(a));std::string out;std::optional<std::uint32_t> prev;bool last_translated=false;
        for(auto ch:cps){c.tick();bool match=from.has(ch);if(match){if(to.chars.empty())continue;auto index=from.complement?to.chars.size()-1:static_cast<std::size_t>(std::find(from.chars.begin(),from.chars.end(),ch)-from.chars.begin());ch=to.chars[std::min(index,to.chars.size()-1)];}
            if(squeeze&&match&&last_translated&&prev&&*prev==ch)continue;out+=utf8(ch);prev=ch;last_translated=match;}
        if(!mut)return sv(out);if(out==str(a))return Value{};a.mutable_string()=std::move(out);return a;});
}
inline void install_string(Registry& r){
    methods(r,"String",{"to_s","to_str"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a;});
    methods(r,"String",{"inspect","dump"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.inspect());});
    methods(r,"String",{"length","size"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(sized(offsets(str(a)).size()-1));});
    methods(r,"String",{"bytesize"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(sized(str(a).size()));});
    methods(r,"String",{"empty?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(str(a).empty());});
    methods(r,"String",{"ascii_only?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(std::all_of(str(a).begin(),str(a).end(),[](unsigned char c){return c<128;}));});
    methods(r,"String",{"valid_encoding?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);try{(void)offsets(str(a));return bv(true);}catch(const Error&){return bv(false);}});
    for(auto op:{"<=>","==","===","!=","eql?","<","<=",">",">="})r.method("String",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){
        args_arity(x,1);std::string_view o=op;if(!x[0].is_string()){if(o=="<=>")return Value{};if(o=="!=")return bv(true);if(o=="=="||o=="==="||o=="eql?")return bv(false);error("ArgumentError","comparison with "+x[0].class_name()+" failed");}
        auto cmp=str(a).compare(str(x[0]));if(o=="<=>")return iv(cmp<0?-1:cmp>0?1:0);if(o=="=="||o=="==="||o=="eql?")return bv(cmp==0);if(o=="!=")return bv(cmp!=0);
        if(o=="<")return bv(cmp<0);if(o=="<=")return bv(cmp<=0);if(o==">")return bv(cmp>0);return bv(cmp>=0);
    });
    methods(r,"String",{"+"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);std::string result=str(a);append_checked(result,str(x[0]));bounded(c,result.size());return sv(result);});
    methods(r,"String",{"*"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return sv(repeat_string(c,str(a),integer(x[0])));});
    methods(r,"String",{"concat"},[](NativeContext& c,const Value& a,const Args& x,const Value&){mutable_object(a);auto out=str(a);for(const auto& v:x){c.tick();append_checked(out,v.is_int()?utf8(v.as_int()):str(v));}bounded(c,out.size());a.mutable_string()=std::move(out);return a;});
    methods(r,"String",{"<<"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1);return c.invoke(a,"concat",x,b);});
    methods(r,"String",{"prepend"},[](NativeContext& c,const Value& a,const Args& x,const Value&){mutable_object(a);std::string out;for(const auto& v:x){c.tick();append_checked(out,str(v));}append_checked(out,str(a));bounded(c,out.size());a.mutable_string()=std::move(out);return a;});
    methods(r,"String",{"replace"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);bounded(c,str(x[0]).size());a.mutable_string()=str(x[0]);return a;});
    methods(r,"String",{"clear"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);a.mutable_string().clear();return a;});
    methods(r,"String",{"[]","slice"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1,2);auto& s=str(a);if(x.size()==1&&x[0].is_string()){auto found=s.find(str(x[0]));return found==s.npos?Value{}:sv(str(x[0]));}
        auto off=offsets(s);auto span=slice_bounds(x,off.size()-1,true);if(!span)return Value{};auto [i,n]=*span;return sv(s.substr(off[i],off[i+n]-off[i]));});
    methods(r,"String",{"byteslice"},[](NativeContext&,const Value& a,const Args& x,const Value&){auto& s=str(a);auto span=slice_bounds(x,s.size(),true);if(!span)return Value{};return sv(s.substr(span->first,span->second));});
    methods(r,"String",{"[]="},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,2,3);mutable_object(a);auto s=str(a);auto rep=str(x.back());std::size_t begin=0,length=0;
        if(x.size()==2&&x[0].is_string()){begin=s.find(str(x[0]));if(begin==s.npos)error("IndexError","string not matched");length=str(x[0]).size();}
        else {auto off=offsets(s);Args indices(x.begin(),x.end()-1);auto span=slice_bounds(indices,off.size()-1,false);if(!span)error("IndexError","index out of string");auto [i,n]=*span;begin=off[i];length=off[i+n]-begin;}
        if(rep.size()>collection_limit-(s.size()-length))error("RangeError","string too large");bounded(c,s.size()-length+rep.size());s.replace(begin,length,rep);a.mutable_string()=std::move(s);return x.back();});
    methods(r,"String",{"getbyte"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);auto p=index(integer(x[0]),str(a).size());return p?iv(static_cast<unsigned char>(str(a)[*p])):Value{};});
    methods(r,"String",{"setbyte"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,2);auto p=index(integer(x[0]),str(a).size());if(!p)error("IndexError","index out of string");auto v=integer(x[1]);a.mutable_string()[*p]=static_cast<char>(static_cast<unsigned char>(v));return x[1];});
    methods(r,"String",{"ord"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto off=offsets(str(a));if(off.size()<2)error("ArgumentError","empty string");return iv(codepoint(std::string_view(str(a)).substr(0,off[1])));});
    methods(r,"String",{"chr"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto off=offsets(str(a));return sv(off.size()<2?"":str(a).substr(0,off[1]));});
    for(auto op:{"chars","bytes","codepoints","each_char","each_byte","each_codepoint"})r.method("String",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0);std::string_view o=op;auto s=str(a);Args out;bool iter=starts(o,"each_");if(iter)require_block(b);
        auto push=[&](Value v){c.tick();if(!nil(b))c.yield(b,{v});else{bounded(c,out.size()+1);out.push_back(std::move(v));}};
        if(o=="bytes"||o=="each_byte")for(unsigned char ch:s)push(iv(ch));
        else {auto off=offsets(s);for(std::size_t i=0;i+1<off.size();++i){auto piece=s.substr(off[i],off[i+1]-off[i]);push(o=="chars"||o=="each_char"?sv(piece):iv(codepoint(piece)));}}
        return nil(b)?av(out):a;
    });
    methods(r,"String",{"split"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0,2);I limit=x.size()==2?integer(x[1]):0;auto out=!x.empty()&&x[0].is_object()&&x[0].ptr()->kind==ObjectKind::Regex?regex_detail::split_regex(c,str(a),x[0],limit):split_string(c,str(a),x.empty()||nil(x[0])?" ":str(x[0]),limit);if(nil(b))return av(out);for(auto& v:out)yielded(c,b,{v});return a;});
    methods(r,"String",{"include?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);return bv(str(a).find(str(x[0]))!=str(a).npos);});
    methods(r,"String",{"start_with?"},[](NativeContext& c,const Value& a,const Args& x,const Value&){for(const auto& p:x){c.tick();if(starts(str(a),str(p)))return bv(true);}return bv(false);});
    methods(r,"String",{"end_with?"},[](NativeContext& c,const Value& a,const Args& x,const Value&){for(const auto& p:x){c.tick();if(ends(str(a),str(p)))return bv(true);}return bv(false);});
    for(auto op:{"index","rindex","byteindex","byterindex"})r.method("String",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){
        args_arity(x,1,2);auto& s=str(a);auto& pattern=str(x[0]);std::string_view o=op;bool byte=starts(o,"byte"),rev=o=="rindex"||o=="byterindex";
        auto off=offsets(s);auto n=byte?s.size():off.size()-1;
        I pos=x.size()==2?integer(x[1]):(rev?sized(n):0);if(rev&&pos>sized(n))pos=sized(n);
        auto p=index(pos,n,true);if(!p)return Value{};auto found=rev?s.rfind(pattern,byte?*p:off[*p]):s.find(pattern,byte?*p:off[*p]);if(found==s.npos)return Value{};
        return iv(sized(byte?found:static_cast<std::size_t>(std::lower_bound(off.begin(),off.end(),found)-off.begin())));
    });
    for(auto op:{"strip","lstrip","rstrip","reverse","upcase","downcase","capitalize","swapcase","chomp","chop","delete_prefix","delete_suffix"}){
        for(bool bang:{false,true}){
            auto method=std::string(op)+(bang?"!":"");
            r.method("String",method,[op,bang](NativeContext& c,const Value& a,const Args& x,const Value&){
                std::string_view o=op;auto s=str(a),out=s;
                if(bang)mutable_object(a);
                if(o=="strip"||o=="lstrip"||o=="rstrip"){args_arity(x,0);out=trim(s,o);}
                else if(o=="upcase"||o=="downcase"||o=="capitalize"||o=="swapcase"){args_arity(x,0);out=case_ascii(s,o);}
                else if(o=="reverse"){args_arity(x,0);auto off=offsets(s);out.clear();for(std::size_t i=off.size()-1;i>0;--i){c.tick();out+=s.substr(off[i-1],off[i]-off[i-1]);}}
                else if(o=="chomp"){args_arity(x,0,1);if(x.empty()||!nil(x[0]))out=chomp(s,x.empty()?"\n":str(x[0]));}
                else if(o=="chop"){args_arity(x,0);auto off=offsets(s);if(ends(s,"\r\n"))out.resize(s.size()-2);else if(off.size()>1)out.resize(off[off.size()-2]);}
                else {args_arity(x,1);auto& p=str(x[0]);if(o=="delete_prefix"&&starts(s,p))out=s.substr(p.size());if(o=="delete_suffix"&&ends(s,p))out.resize(s.size()-p.size());}
                if(!bang)return sv(out);
                if(o=="reverse"){a.mutable_string()=std::move(out);return a;}
                if(out==s)return Value{};a.mutable_string()=std::move(out);return a;
            });
        }
    }
    for(auto op:{"sub","gsub"})for(bool bang:{false,true})r.method("String",std::string(op)+(bang?"!":""),[op,bang](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,nil(b)?2:1,2);auto s=str(a);if(bang)mutable_object(a);bool changed=false;std::string out;auto replacement=x.size()>1?x[1]:Value{};auto block=x.size()>1?Value{}:b;if(x[0].is_object()&&x[0].ptr()->kind==ObjectKind::Regex)out=regex_detail::substitute_regex(c,s,x[0],replacement,block,std::string_view(op)=="gsub",changed);else{auto& pattern=str(x[0]);changed=s.find(pattern)!=s.npos;out=substitute(c,s,pattern,replacement,block,std::string_view(op)=="gsub");}bounded(c,out.size());if(!bang)return sv(out);if(!changed)return Value{};a.mutable_string()=std::move(out);return a;
    });
    for(auto op:{"partition","rpartition"})r.method("String",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);auto& s=str(a);auto& sep=str(x[0]);bool rev=std::string_view(op)=="rpartition";auto p=rev?s.rfind(sep):s.find(sep);if(p==s.npos)return av(rev?Args{sv(""),sv(""),sv(s)}:Args{sv(s),sv(""),sv("")});return av({sv(s.substr(0,p)),sv(sep),sv(s.substr(p+sep.size()))});});
    for(auto op:{"center","ljust","rjust"})r.method("String",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1,2);auto s=str(a);I target=integer(x[0]);auto n=offsets(s).size()-1;if(target<=sized(n))return sv(s);auto delta=count(target-sized(n));auto pad=x.size()==2?str(x[1]):" ";auto po=offsets(pad);if(po.size()<2)error("ArgumentError","zero width padding");
        auto build=[&](std::size_t k){std::string out;for(std::size_t i=0;i<k;++i){c.tick();auto j=i%(po.size()-1);append_checked(out,std::string_view(pad).substr(po[j],po[j+1]-po[j]));}return out;};std::string_view o=op;auto left=o=="rjust"?delta:o=="center"?delta/2:0;auto out=build(left);append_checked(out,s);append_checked(out,build(delta-left));bounded(c,out.size());return sv(out);});
    methods(r,"String",{"to_i"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);return parse_int(c,str(a),x.empty()?10:integer(x[0]),false);});
    methods(r,"String",{"hex"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return parse_int(c,str(a),16,false);});
    methods(r,"String",{"oct"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return parse_int(c,str(a),8,false);});
    methods(r,"String",{"to_f"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return fv(parse_float(str(a),false));});
    methods(r,"String",{"to_sym","intern"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return Value::symbol(str(a));});
    for(auto op:{"lines","each_line"})r.method("String",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0,1);if(std::string_view(op)=="each_line")require_block(b);
        auto s=str(a);Args out;auto emit=[&](std::string v){c.tick();if(nil(b)){bounded(c,out.size()+1);out.push_back(sv(v));}else c.yield(b,{sv(v)});};
        auto sep=x.empty()?sv("\n"):x[0];if(nil(sep)){if(!s.empty())emit(s);}
        else {auto delim=str(sep);if(delim.empty())error("NotImplementedError","paragraph mode not implemented");std::size_t p=0;while(p<s.size()){auto e=s.find(delim,p);if(e==s.npos){emit(s.substr(p));break;}e+=delim.size();emit(s.substr(p,e-p));p=e;}}
        return nil(b)?av(out):a;});
}
} // namespace core_detail
namespace core_detail {
inline const Args& arr(const Value& v){if(!v.is_array())error("TypeError","no implicit conversion of "+v.class_name()+" into Array");return v.array_items();}
inline Args& mutable_array(const Value& v){mutable_object(v);return v.array_items();}
inline Value slice_array(const Value& a,const Args& x){auto& v=arr(a);auto span=slice_bounds(x,v.size(),true);if(!span)return {};
    auto [i,n]=*span;if(x.size()==1&&!x[0].is_range())return v[i];return av(Args(v.begin()+static_cast<std::ptrdiff_t>(i),v.begin()+static_cast<std::ptrdiff_t>(i+n)));}
inline I array_index_arg(NativeContext& c,const Value& value){
    if(value.is_int())return value.as_int();
    if(value.is_float()){
        auto d=value.as_double();
        if(!std::isfinite(d)||d< -0x1p63||d>=0x1p63)error("RangeError","array index outside Integer range");
        return static_cast<I>(d);
    }
    if(!c.invoke(value,"respond_to?",{Value::symbol("to_int")}).truthy())
        error("TypeError","no implicit conversion of "+value.class_name()+" into Integer");
    auto converted=c.invoke(value,"to_int");
    if(!converted.is_int())error("TypeError","to_int did not return Integer");
    return converted.as_int();
}
inline Value array_at(NativeContext& c,const Value& a,const Value& at){
    auto pos=array_index_arg(c,at);
    auto i=index(pos,arr(a).size());
    return i?arr(a)[*i]:Value{};
}
struct ArraySpan {
    I start;
    std::uint64_t length;
};
inline ArraySpan array_range_span(NativeContext& c,const Value& a,const Value& range){
    auto r=range.ptr();
    auto start=nil(r->first)?0:array_index_arg(c,r->first);
    auto end=nil(r->last)?std::optional<I>{}:array_index_arg(c,r->last);
    auto size=sized(arr(a).size());
    if(start<0)start+=size;
    auto stop=end.value_or(size);
    if(stop<0)stop+=size;
    if(start<0||stop<start)return {start,0};
    auto length=static_cast<std::uint64_t>(stop-start);
    if(end&&!r->exclusive)++length;
    return {start,length};
}
inline std::optional<ArraySpan> array_span(NativeContext& c,const Value& a,const Args& x){
    if(x.size()==1&&x[0].is_range())return array_range_span(c,a,x[0]);
    auto start=array_index_arg(c,x[0]);
    auto length=x.size()==2?array_index_arg(c,x[1]):1;
    if(length<0)return std::nullopt;
    if(start<0)start+=sized(arr(a).size());
    return ArraySpan{start,static_cast<std::uint64_t>(length)};
}
inline Value array_slice(NativeContext& c,const Value& a,const Args& x,bool remove){
    args_arity(x,1,2);
    if(remove)mutable_object(a);
    auto span=array_span(c,a,x);
    if(remove)mutable_object(a); // Index conversion may freeze the receiver.
    auto& values=arr(a);
    if(!span||span->start<0||span->start>sized(values.size()))return {};
    auto start=static_cast<std::size_t>(span->start);
    auto length=static_cast<std::size_t>(std::min<std::uint64_t>(span->length,values.size()-start));
    bool scalar=x.size()==1&&!x[0].is_range();
    if(scalar&&length==0)return {};
    auto first=values.begin()+static_cast<std::ptrdiff_t>(start);
    auto last=first+static_cast<std::ptrdiff_t>(length);
    auto result=scalar?*first:av(Args(first,last));
    if(remove){
        auto& items=a.array_items();
        items.erase(items.begin()+static_cast<std::ptrdiff_t>(start),
                    items.begin()+static_cast<std::ptrdiff_t>(start+length));
    }
    return result;
}
inline void flatten_array(NativeContext& c,const Value& v,Args& out,I depth,std::unordered_set<const Object*>& stack){
    if(depth!=0&&v.is_array()){
        auto ptr=v.ptr().get();if(!stack.insert(ptr).second)error("ArgumentError","tried to flatten recursive array");
        if(stack.size()>c.limits().max_depth)error("SystemStackError","recursive flatten depth exceeded");
        for(const auto& item:arr(v)){c.tick();flatten_array(c,item,out,depth<0?-1:depth-1,stack);}stack.erase(ptr);
    }else{bounded(c,out.size()+1);out.push_back(v);}
}
inline std::string join_array(NativeContext& c,const Value& v,std::string_view sep,std::unordered_set<const Object*>& stack){
    if(!stack.insert(v.ptr().get()).second)error("ArgumentError","recursive array join");
    if(stack.size()>c.limits().max_depth)error("SystemStackError","recursive join depth exceeded");
    std::string out;bool first=true;
    for(const auto& item:arr(v)){c.tick();if(!first)append_checked(out,sep);first=false;
        if(item.is_array())append_checked(out,join_array(c,item,sep,stack));
        else append_checked(out,item.to_s());}
    stack.erase(v.ptr().get());return out;
}
inline Args sorted_values(NativeContext& c,Args values,const Value& b,bool by){
    struct Entry{Value value,key;};std::vector<Entry> rows;rows.reserve(values.size());
    for(const auto& v:values)rows.push_back({v,by?yielded(c,b,{v}):v});
    // Bottom-up stable merge sort: unlike std::sort, unsafe user comparators
    // cannot violate C++ strict weak ordering preconditions.
    auto less=[&](const Entry& x,const Entry& y){c.tick();return by||nil(b)?compare(c,x.key,y.key)<0:integer(c.yield(b,{x.value,y.value}))<0;};
    std::vector<Entry> tmp(rows.size());
    for(std::size_t width=1;width<rows.size();width*=2){
        for(std::size_t left=0;left<rows.size();left+=2*width){
            auto mid=std::min(rows.size(),left+width),right=std::min(rows.size(),left+2*width);auto p=left,q=mid;
            for(std::size_t i=left;i<right;++i)tmp[i]=q==right||(p<mid&&!less(rows[q],rows[p]))?rows[p++]:rows[q++];
        }rows.swap(tmp);if(width>rows.size()/2)break;
    }
    Args result;result.reserve(rows.size());for(auto& row:rows)result.push_back(std::move(row.value));return result;
}
inline Value reduce_values(NativeContext& c,const Args& values,const Args& x,const Value& b){
    args_arity(x,nil(b)?1:0,nil(b)?2:1);std::size_t i=0;Value acc;std::string op;
    if(nil(b)){op=name(x.back());if(x.size()==2)acc=x[0];else if(!values.empty())acc=values[i++];else return {};}
    else if(!x.empty())acc=x[0];else if(!values.empty())acc=values[i++];else return {};
    for(;i<values.size();++i){c.tick();acc=nil(b)?c.invoke(acc,op,{values[i]}):c.yield(b,{acc,values[i]});}
    return acc;
}
inline Value array_compare(NativeContext& c,const Value& a,const Value& b){
    if(!b.is_array())return {};auto lhs=arr(a),rhs=arr(b);
    for(std::size_t i=0;i<std::min(lhs.size(),rhs.size());++i){c.tick();auto result=c.invoke(lhs[i],"<=>",{rhs[i]});if(nil(result)||integer(result)!=0)return result;}
    return iv(lhs.size()<rhs.size()?-1:lhs.size()>rhs.size()?1:0);
}
inline Value sum_values(NativeContext& c,const Args& values,const Args& x,const Value& b){
    args_arity(x,0,1);auto sum=x.empty()?zero():x[0];for(auto& v:values){c.tick();auto item=nil(b)?v:c.yield(b,{v});sum=c.invoke(sum,"+",{item});}return sum;
}
inline void install_array(Registry& r){
    methods(r,"Class:Array",{"new"},[](NativeContext& c,const Value&,const Args& x,const Value& b){
        args_arity(x,0,2);if(x.empty())return av();if(x.size()==1&&x[0].is_array())return av(arr(x[0]));
        auto n=count(integer(x[0]));bounded(c,n);Args out;out.reserve(n);for(std::size_t i=0;i<n;++i){c.tick();out.push_back(nil(b)?(x.size()==2?x[1]:Value{}):c.yield(b,{iv(sized(i))}));}return av(out);});
    methods(r,"Class:Array",{"[]"},[](NativeContext& c,const Value&,const Args& x,const Value&){bounded(c,x.size());return av(x);});
    methods(r,"Array",{"to_a","to_ary","deconstruct"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a;});
    methods(r,"Array",{"length","size"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(sized(arr(a).size()));});
    methods(r,"Array",{"empty?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(arr(a).empty());});
    methods(r,"Array",{"[]","slice"},[](NativeContext& c,const Value& a,const Args& x,const Value&){return array_slice(c,a,x,false);});
    methods(r,"Array",{"slice!"},[](NativeContext& c,const Value& a,const Args& x,const Value&){return array_slice(c,a,x,true);});
    methods(r,"Array",{"at"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return array_at(c,a,x[0]);});
    methods(r,"Array",{"[]="},[](NativeContext& c,const Value& a,const Args& x,const Value&){
        args_arity(x,2,3);
        mutable_object(a);
        const auto& replacement=x.back();
        bool range=x.size()==2&&x[0].is_range();
        bool single=x.size()==2&&!range;
        ArraySpan span{};
        I length=1;
        if(range){
            // Range endpoints are resolved before replacement coercion runs Ruby code.
            span=array_range_span(c,a,x[0]);
            if(span.start<0)error("RangeError","range begins before array");
        }else{
            span.start=array_index_arg(c,x[0]);
            if(!single)length=array_index_arg(c,x[1]);
        }
        auto items=replacement;
        if(!single&&!items.is_array()&&c.invoke(items,"respond_to?",{Value::symbol("to_ary")}).truthy()){
            auto converted=c.invoke(items,"to_ary");
            if(!nil(converted)){
                if(!converted.is_array())error("TypeError","to_ary did not return Array");
                items=std::move(converted);
            }
        }
        auto& values=mutable_array(a);
        if(!range){
            if(length<0)error("IndexError","negative length");
            if(span.start<0)span.start+=sized(values.size());
            if(span.start<0)error("IndexError","index too small for array");
            span.length=static_cast<std::uint64_t>(length);
        }
        auto start=count(span.start);
        if(single){
            bounded(c,std::max(start+1,values.size()));
            if(start>=values.size())values.resize(start+1);
            values[start]=std::move(items);
            return replacement;
        }
        auto prefix=std::min(start,values.size());
        auto remove=static_cast<std::size_t>(std::min<std::uint64_t>(span.length,values.size()-prefix));
        auto retained=std::max(start,values.size())-remove;
        auto insert_count=items.is_array()?arr(items).size():1;
        bounded(c,retained+insert_count);
        Args updated;
        updated.reserve(retained+insert_count);
        auto first=values.begin()+static_cast<std::ptrdiff_t>(prefix);
        updated.insert(updated.end(),values.begin(),first);
        updated.resize(start);
        if(items.is_array()){
            const auto& inserted=arr(items);
            updated.insert(updated.end(),inserted.begin(),inserted.end());
        }else{
            updated.push_back(std::move(items));
        }
        updated.insert(updated.end(),first+static_cast<std::ptrdiff_t>(remove),values.end());
        values=std::move(updated);
        return replacement;
    });
    methods(r,"Array",{"fetch"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1,2);auto p=index(integer(x[0]),arr(a).size());if(p)return arr(a)[*p];if(!nil(b))return yielded(c,b,{x[0]});if(x.size()==2)return x[1];error("IndexError","index outside array");});
    methods(r,"Array",{"values_at"},[](NativeContext& c,const Value& a,const Args& x,const Value&){
        Args out;
        for(const auto& selector:x){
            c.tick();
            if(!selector.is_range()){
                bounded(c,out.size()+1);
                out.push_back(array_at(c,a,selector));
                continue;
            }
            auto span=array_range_span(c,a,selector);
            if(span.start<0)error("RangeError","range begins before array");
            if(span.length>collection_limit-out.size())error("RangeError","array too large");
            bounded(c,out.size()+static_cast<std::size_t>(span.length));
            const auto& values=arr(a);
            for(std::uint64_t i=0;i<span.length;++i){
                c.tick();
                auto pos=static_cast<std::uint64_t>(span.start)+i;
                out.push_back(pos<values.size()?values[static_cast<std::size_t>(pos)]:Value{});
            }
        }
        return av(out);
    });
    for(auto op:{"first","last","take","drop"})r.method("Array",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){
        auto& v=arr(a);std::string_view o=op;args_arity(x,o=="take"||o=="drop"?1:0,1);
        if(x.empty())return v.empty()?Value{}:o=="first"?v.front():v.back();
        auto n=std::min(v.size(),count(integer(x[0])));auto p=v.begin(),q=v.end();
        if(o=="last")p=q-static_cast<std::ptrdiff_t>(n);else if(o=="drop")p+=static_cast<std::ptrdiff_t>(n);else q=p+static_cast<std::ptrdiff_t>(n);
        return av(Args(p,q));
    });
    methods(r,"Array",{"push","append"},[](NativeContext& c,const Value& a,const Args& x,const Value&){auto& v=mutable_array(a);bounded(c,v.size()+x.size());v.insert(v.end(),x.begin(),x.end());return a;});
    methods(r,"Array",{"<<"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);auto& v=mutable_array(a);bounded(c,v.size()+1);v.push_back(x[0]);return a;});
    methods(r,"Array",{"concat"},[](NativeContext& c,const Value& a,const Args& x,const Value&){auto& v=mutable_array(a);Args out=v;for(auto& v2:x){c.tick();auto& add=arr(v2);bounded(c,out.size()+add.size());out.insert(out.end(),add.begin(),add.end());}v=std::move(out);return a;});
    methods(r,"Array",{"unshift","prepend"},[](NativeContext& c,const Value& a,const Args& x,const Value&){auto& v=mutable_array(a);bounded(c,v.size()+x.size());v.insert(v.begin(),x.begin(),x.end());return a;});
    methods(r,"Array",{"insert"},[](NativeContext& c,const Value& a,const Args& x,const Value&){if(x.empty())error("ArgumentError","insert expects index");auto& v=mutable_array(a);auto pos=integer(x[0]);if(pos<0)pos=add(pos,add(sized(v.size()),1));if(pos<0)error("IndexError","index outside array");auto p=count(pos);if(x.size()==1)return a;bounded(c,std::max(v.size(),p)+x.size()-1);if(p>v.size())v.resize(p);v.insert(v.begin()+static_cast<std::ptrdiff_t>(p),x.begin()+1,x.end());return a;});
    for(auto op:{"pop","shift"})r.method("Array",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0,1);auto& v=mutable_array(a);bool back=std::string_view(op)=="pop";if(x.empty()){if(v.empty())return Value{};auto result=back?v.back():v.front();if(back)v.pop_back();else v.erase(v.begin());return result;}
        auto n=std::min(v.size(),count(integer(x[0])));auto p=back?v.end()-static_cast<std::ptrdiff_t>(n):v.begin();auto q=p+static_cast<std::ptrdiff_t>(n);Args out(p,q);v.erase(p,q);return av(out);});
    methods(r,"Array",{"clear"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);mutable_array(a).clear();return a;});
    methods(r,"Array",{"replace"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);auto& v=mutable_array(a);bounded(c,arr(x[0]).size());v=arr(x[0]);return a;});
    methods(r,"Array",{"delete_at"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);auto& v=mutable_array(a);auto p=index(integer(x[0]),v.size());if(!p)return Value{};auto value=v[*p];v.erase(v.begin()+static_cast<std::ptrdiff_t>(*p));return value;});
    methods(r,"Array",{"delete"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1);auto& v=mutable_array(a);auto old=v.size();v.erase(std::remove_if(v.begin(),v.end(),[&](const Value& value){c.tick();return eq(value,x[0]);}),v.end());if(old!=v.size())return x[0];return nil(b)?Value{}:yielded(c,b,{});});
    methods(r,"Array",{"include?"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);for(auto& v:arr(a)){c.tick();if(eq(v,x[0]))return bv(true);}return bv(false);});
    for(auto op:{"index","find_index","rindex"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0,1);if(x.empty())require_block(b);auto v=arr(a);bool reverse=std::string_view(op)=="rindex";
        for(std::size_t k=0;k<v.size();++k){auto i=reverse?v.size()-1-k:k;c.tick();if(x.empty()?c.yield(b,{v[i]}).truthy():eq(v[i],x[0]))return iv(sized(i));}return Value{};});
    methods(r,"Array",{"count"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0,1);auto v=arr(a);I n=0;if(x.empty()&&nil(b))return iv(sized(v.size()));for(auto& item:v){c.tick();if(x.empty()?c.yield(b,{item}).truthy():eq(item,x[0]))++n;}return iv(n);});
    for(auto op:{"each","each_index","each_with_index","reverse_each"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0);require_block(b);std::string_view o=op;
        if(o=="reverse_each"){auto v=arr(a);for(auto p=v.rbegin();p!=v.rend();++p)yielded(c,b,{*p});}
        else for(std::size_t i=0;i<arr(a).size();++i){auto item=arr(a)[i];yielded(c,b,o=="each_index"?Args{iv(sized(i))}:o=="each_with_index"?Args{item,iv(sized(i))}:Args{item});}
        return a;
    });
    for(auto op:{"map","collect","select","filter","reject","flat_map","collect_concat","map!","collect!","select!","filter!","reject!","keep_if","delete_if"})
        r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
            args_arity(x,0);require_block(b);std::string_view o=op;bool mut=ends(o,"!")||o=="keep_if"||o=="delete_if";if(mut)mutable_object(a);
            auto v=arr(a);Args out;for(auto& item:v){auto mapped=yielded(c,b,{item});
                if(starts(o,"map")||o=="collect"||o=="collect!")out.push_back(mapped);
                else if(o=="flat_map"||o=="collect_concat"){if(mapped.is_array()){bounded(c,out.size()+arr(mapped).size());out.insert(out.end(),arr(mapped).begin(),arr(mapped).end());}else out.push_back(mapped);}
                else if(mapped.truthy()!=(starts(o,"reject")||o=="delete_if"))out.push_back(item);
                bounded(c,out.size());
            }
            if(!mut)return av(out);auto same_size=out.size()==v.size();mutable_array(a)=std::move(out);if(ends(o,"!")&&o!="map!"&&o!="collect!"&&same_size)return Value{};return a;
        });
    for(auto op:{"all?","any?","none?","one?"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0,1);auto v=arr(a);std::string_view o=op;std::size_t n=0;
        for(auto& item:v){c.tick();bool yes=x.size()?c.invoke(x[0],"===",{item}).truthy():nil(b)?item.truthy():c.yield(b,{item}).truthy();if(yes)++n;
            if(o=="any?"&&yes)return bv(true);if(o=="all?"&&!yes||o=="none?"&&yes||o=="one?"&&n>1)return bv(false);}
        return bv(o=="all?"||o=="none?"||o=="one?"&&n==1);
    });
    for(auto op:{"find","detect"})r.method("Array",op,[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0,1);require_block(b);auto v=arr(a);for(auto& item:v)if(yielded(c,b,{item}).truthy())return item;if(!x.empty()&&!nil(x[0]))return c.invoke(x[0],"call");return Value{};});
    methods(r,"Array",{"inject","reduce"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){return reduce_values(c,arr(a),x,b);});
    methods(r,"Array",{"sum"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){return sum_values(c,arr(a),x,b);});
    for(auto op:{"min","max","minmax","min_by","max_by"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0,1);auto v=arr(a);std::string_view o=op;bool by=ends(o,"_by");if(by)require_block(b);
        if(!x.empty()){if(o=="minmax")error("ArgumentError","minmax has no count argument");auto n=std::min(v.size(),count(integer(x[0])));auto sorted=sorted_values(c,v,b,by);if(starts(o,"max"))std::reverse(sorted.begin(),sorted.end());sorted.resize(n);return av(sorted);}
        if(v.empty())return o=="minmax"?av({Value{},Value{}}):Value{};auto low=v.front(),high=v.front();auto lk=by?yielded(c,b,{low}):low,hk=lk;
        for(std::size_t i=1;i<v.size();++i){auto item=v[i],key=by?yielded(c,b,{item}):item;auto comp=[&](const Value& lhs,const Value& rhs){c.tick();return nil(b)||by?compare(c,lhs,rhs):integer(c.yield(b,{lhs,rhs}));};if(comp(key,lk)<0){lk=key;low=item;}if(comp(key,hk)>0){hk=key;high=item;}}
        if(o=="minmax")return av({low,high});return starts(o,"min")?low:high;});
    for(auto op:{"sort","sort!","sort_by","sort_by!"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);std::string_view o=op;if(ends(o,"!"))mutable_object(a);bool by=starts(o,"sort_by");if(by)require_block(b);auto out=sorted_values(c,arr(a),b,by);if(ends(o,"!")){mutable_array(a)=std::move(out);return a;}return av(out);});
    for(auto op:{"compact","compact!","uniq","uniq!"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);std::string_view o=op;bool mut=ends(o,"!");if(mut)mutable_object(a);auto v=arr(a);Args out,keys;for(auto& item:v){c.tick();if(starts(o,"compact")){if(!nil(item))out.push_back(item);}else{auto key=nil(b)?item:c.yield(b,{item});bool found=false;for(auto& k:keys){c.tick();if(eql(k,key)){found=true;break;}}if(!found){out.push_back(item);keys.push_back(key);}}}if(!mut)return av(out);if(v.size()==out.size())return Value{};mutable_array(a)=std::move(out);return a;});
    for(auto op:{"flatten","flatten!"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);auto depth=x.empty()?-1:integer(x[0]);bool mut=std::string_view(op)=="flatten!";if(mut)mutable_object(a);Args out;std::unordered_set<const Object*> stack;flatten_array(c,a,out,depth<0?-1:add(depth,1),stack);if(!mut)return av(out);if(out.size()==arr(a).size()&&std::equal(out.begin(),out.end(),arr(a).begin(),[](const Value& l,const Value& r){return eql(l,r);}))return Value{};mutable_array(a)=std::move(out);return a;});
    methods(r,"Array",{"join"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);std::unordered_set<const Object*> stack;auto s=join_array(c,a,x.empty()||nil(x[0])?"":str(x[0]),stack);bounded(c,s.size());return sv(s);});
    methods(r,"Array",{"+"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);auto v=arr(a);auto& rhs=arr(x[0]);bounded(c,v.size()+rhs.size());v.insert(v.end(),rhs.begin(),rhs.end());return av(v);});
    methods(r,"Array",{"*"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);if(x[0].is_string()){std::unordered_set<const Object*> stack;return sv(join_array(c,a,str(x[0]),stack));}auto n=count(integer(x[0]));auto v=arr(a);if(n&&v.size()>collection_limit/n)error("RangeError","array too large");bounded(c,n*v.size());Args out;out.reserve(n*v.size());for(std::size_t i=0;i<n;++i){c.tick();out.insert(out.end(),v.begin(),v.end());}return av(out);});
    for(auto op:{"-","&","|","difference","intersection","union"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){
        std::string_view o=op;if(o=="-"||o=="&"||o=="|")args_arity(x,1);auto v=arr(a);Args out;
        auto found=[&](const Args& xs,const Value& val){for(auto& t:xs){c.tick();if(eql(val,t))return true;}return false;};
        if(o=="|"||o=="union"){for(auto& array:x)for(auto& item:arr(array)){bounded(c,v.size()+1);v.push_back(item);}for(auto& item:v)if(!found(out,item))out.push_back(item);}
        else for(auto& item:v){bool retain=o=="&"||o=="intersection";for(auto& array:x){auto has=found(arr(array),item);if((o=="-"||o=="difference")&&has){retain=false;goto done_retain;}if((o=="&"||o=="intersection")&&!has){retain=false;goto done_retain;}}if(o=="-"||o=="difference")retain=true;
            done_retain:if(retain&&((o=="-"||o=="difference")||!found(out,item)))out.push_back(item);}
        return av(out);
    });
    methods(r,"Array",{"<=>"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return array_compare(c,a,x[0]);});
    for(auto op:{"reverse","reverse!","rotate","rotate!"})r.method("Array",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){std::string_view o=op;bool rotate=starts(o,"rotate");args_arity(x,0,rotate?1:0);bool mut=ends(o,"!");if(mut)mutable_object(a);auto v=arr(a);if(rotate&&!v.empty()){auto shift=mod_i(x.empty()?1:integer(x[0]),sized(v.size()));std::rotate(v.begin(),v.begin()+shift,v.end());}else if(!rotate)std::reverse(v.begin(),v.end());if(mut){mutable_array(a)=std::move(v);return a;}return av(v);});
    methods(r,"Array",{"zip"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){for(auto& val:x)(void)arr(val);Args out;auto v=arr(a);for(std::size_t i=0;i<v.size();++i){c.tick();Args row{v[i]};for(auto& val:x){c.tick();row.push_back(i<arr(val).size()?arr(val)[i]:Value{});}if(nil(b))out.push_back(av(row));else c.yield(b,{av(row)});}return nil(b)?av(out):Value{};});
    methods(r,"Array",{"transpose"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);auto& v=arr(a);if(v.empty())return av();auto n=arr(v[0]).size();for(auto& row:v)if(arr(row).size()!=n)error("IndexError","element size differs");if(n&&v.size()>collection_limit/n)error("RangeError","transpose exceeds limit");Args out;for(std::size_t i=0;i<n;++i){Args col;for(auto& row:v){c.tick();col.push_back(arr(row)[i]);}out.push_back(av(col));}return av(out);});
    for(auto op:{"assoc","rassoc"})r.method("Array",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);auto n=std::string_view(op)=="assoc"?0u:1u;for(auto& row:arr(a)){c.tick();if(row.is_array()&&arr(row).size()>n&&eq(arr(row)[n],x[0]))return row;}return Value{};});
    methods(r,"Array",{"dig"},[](NativeContext& c,const Value& a,const Args& x,const Value&){if(x.empty())error("ArgumentError","dig expects index");auto v=slice_array(a,{x[0]});if(nil(v)||x.size()==1)return v;return c.invoke(v,"dig",Args(x.begin()+1,x.end()));});
    methods(r,"Array",{"to_h"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);auto h=Value::hash();auto v=arr(a);for(auto& item:v){auto row=nil(b)?item:yielded(c,b,{item});if(!row.is_array()||arr(row).size()!=2)error("TypeError","wrong element type or length for array to_h");hash_set(h,arr(row)[0],arr(row)[1]);}return h;});
}
} // namespace core_detail
namespace core_detail {
inline const Value::Hash& hmap(const Value& v){if(!v.is_hash())error("TypeError","no implicit conversion of "+v.class_name()+" into Hash");return v.hash_items();}
inline std::optional<std::size_t> key_index(const Value& h,const Value& key){const auto& items=hmap(h);for(std::size_t i=0;i<items.size();++i)if(items[i].first.eql(key))return i;return std::nullopt;}
inline Value default_value(NativeContext& c,const Value& a,const Value& key){auto o=a.ptr();if(o->last.is_proc())return yielded(c,o->last,{a,key});return o->first;}
inline Value lookup_hash(NativeContext& c,const Value& h,const Value& key){auto p=key_index(h,key);return p?hmap(h)[*p].second:default_value(c,h,key);}
inline Args hash_rows(const Value& a){Args out;for(auto& [key,value]:hmap(a))out.push_back(av({key,value}));return out;}
inline void install_hash(Registry& r){
    methods(r,"Class:Hash",{"new"},[](NativeContext&,const Value&,const Args& x,const Value& b){args_arity(x,0,1);if(!x.empty()&&!nil(b))error("ArgumentError","wrong number of arguments with default block");auto h=Value::hash();if(!x.empty())h.ptr()->first=x[0];h.ptr()->last=b;return h;});
    methods(r,"Class:Hash",{"[]"},[](NativeContext& c,const Value&,const Args& x,const Value&){
        auto h=Value::hash();bounded(c,x.size());
        if(x.size()==1&&x[0].is_hash()){for(auto& [k,v]:hmap(x[0]))hash_set(h,k,v);return h;}
        if(x.size()==1&&x[0].is_array()){for(auto& row:arr(x[0])){c.tick();if(!row.is_array()||arr(row).empty()||arr(row).size()>2)error("ArgumentError","invalid pair");hash_set(h,arr(row)[0],arr(row).size()==2?arr(row)[1]:Value{});}return h;}
        if(x.size()%2)error("ArgumentError","odd number of arguments for Hash");
        for(std::size_t i=0;i<x.size();i+=2)hash_set(h,x[i],x[i+1]);return h;
    });
    methods(r,"Hash",{"[]"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return lookup_hash(c,a,x[0]);});
    methods(r,"Hash",{"[]=","store"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,2);mutable_object(a);if(!key_index(a,x[0]))bounded(c,hmap(a).size()+1);hash_set(a,x[0],x[1]);return x[1];});
    methods(r,"Hash",{"default"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);if(x.empty()&&a.ptr()->last.is_proc())return Value{};return default_value(c,a,x.empty()?Value{}:x[0]);});
    methods(r,"Hash",{"default="},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);mutable_object(a);a.ptr()->first=x[0];a.ptr()->last={};return x[0];});
    methods(r,"Hash",{"default_proc"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a.ptr()->last;});
    methods(r,"Hash",{"default_proc="},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);mutable_object(a);if(!nil(x[0])&&!x[0].is_proc())error("TypeError","default_proc must be Proc or nil");a.ptr()->last=x[0];a.ptr()->first={};return x[0];});
    methods(r,"Hash",{"length","size"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(sized(hmap(a).size()));});
    methods(r,"Hash",{"empty?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(hmap(a).empty());});
    methods(r,"Hash",{"key?","has_key?","include?","member?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);return bv(bool(key_index(a,x[0])));});
    methods(r,"Hash",{"value?","has_value?"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);for(auto& [key,v]:hmap(a)){(void)key;c.tick();if(eq(v,x[0]))return bv(true);}return bv(false);});
    methods(r,"Hash",{"key"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);for(auto& [key,v]:hmap(a)){c.tick();if(eq(v,x[0]))return key;}return Value{};});
    methods(r,"Hash",{"fetch"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1,2);auto found=key_index(a,x[0]);if(found)return hmap(a)[*found].second;if(!nil(b))return yielded(c,b,{x[0]});if(x.size()==2)return x[1];error("KeyError","key not found: "+x[0].inspect());});
    methods(r,"Hash",{"values_at"},[](NativeContext& c,const Value& a,const Args& x,const Value&){Args out;for(auto& key:x){c.tick();out.push_back(lookup_hash(c,a,key));}return av(out);});
    methods(r,"Hash",{"fetch_values"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){Args out;for(auto& key:x){c.tick();auto found=key_index(a,key);if(found)out.push_back(hmap(a)[*found].second);else if(!nil(b))out.push_back(c.yield(b,{key}));else error("KeyError","key not found: "+key.inspect());}return av(out);});
    methods(r,"Hash",{"keys"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);Args out;for(auto& [k,v]:hmap(a)){(void)v;out.push_back(k);}return av(out);});
    methods(r,"Hash",{"values"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);Args out;for(auto& [k,v]:hmap(a)){(void)k;out.push_back(v);}return av(out);});
    methods(r,"Hash",{"to_a"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return av(hash_rows(a));});
    methods(r,"Hash",{"to_hash"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a;});
    methods(r,"Hash",{"to_h"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0);if(nil(b))return a;auto out=Value::hash();auto rows=hmap(a);for(auto& [key,v]:rows){auto pair=yielded(c,b,{key,v});if(!pair.is_array()||arr(pair).size()!=2)error("TypeError","block must return two element Array");hash_set(out,arr(pair)[0],arr(pair)[1]);}return out;});
    methods(r,"Hash",{"clear"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);mutable_object(a);a.hash_items().clear();return a;});
    methods(r,"Hash",{"delete"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1);mutable_object(a);if(auto found=key_index(a,x[0])){auto value=hmap(a)[*found].second;auto& m=a.hash_items();m.erase(m.begin()+static_cast<std::ptrdiff_t>(*found));return value;}return nil(b)?Value{}:yielded(c,b,{x[0]});});
    methods(r,"Hash",{"shift"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);mutable_object(a);auto& m=a.hash_items();if(m.empty())return default_value(c,a,Value{});auto row=m.front();m.erase(m.begin());return av({row.first,row.second});});
    methods(r,"Hash",{"replace"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);mutable_object(a);bounded(c,hmap(x[0]).size());a.hash_items()=hmap(x[0]);a.ptr()->first=x[0].ptr()->first;a.ptr()->last=x[0].ptr()->last;return a;});
    for(auto op:{"each","each_pair","each_key","each_value","map","collect"})r.method("Hash",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);require_block(b);auto rows=hmap(a);std::string_view o=op;Args out;
        for(auto& [key,v]:rows){auto value=yielded(c,b,o=="each_key"?Args{key}:o=="each_value"?Args{v}:Args{av({key,v})});if(o=="map"||o=="collect")out.push_back(value);}
        return (o=="map"||o=="collect")?av(out):a;});
    for(auto op:{"select","filter","reject","select!","filter!","reject!","keep_if","delete_if","compact","compact!"})r.method("Hash",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        args_arity(x,0);std::string_view o=op;bool mut=ends(o,"!")||o=="keep_if"||o=="delete_if",compact=starts(o,"compact");if(mut)mutable_object(a);if(!compact)require_block(b);
        auto rows=hmap(a);Value::Hash out;
        for(auto& [key,v]:rows){c.tick();bool keep=compact?!nil(v):c.yield(b,{key,v}).truthy()!= (starts(o,"reject")||o=="delete_if");if(keep)out.emplace_back(key,v);}
        if(!mut)return Value::hash(out);bool unchanged=out.size()==rows.size();a.hash_items()=std::move(out);return unchanged&&ends(o,"!")?Value{}:a;
    });
    for(auto op:{"merge","merge!","update"})r.method("Hash",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){
        std::string_view o=op;bool mut=o!="merge";if(mut)mutable_object(a);
        auto out=Value::hash(hmap(a));out.ptr()->first=a.ptr()->first;out.ptr()->last=a.ptr()->last;
        for(auto& rhs:x){auto rows=hmap(rhs);for(auto& [key,v]:rows){c.tick();auto found=key_index(out,key);auto value=found&&!nil(b)?c.yield(b,{key,hmap(out)[*found].second,v}):v;if(!found)bounded(c,hmap(out).size()+1);hash_set(out,key,value);}}
        if(mut){a.hash_items()=out.hash_items();return a;}return out;
    });
    methods(r,"Hash",{"invert"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);auto h=Value::hash();for(auto& [key,value]:hmap(a)){c.tick();hash_set(h,value,key);}return h;});
    for(auto op:{"transform_keys","transform_values","transform_keys!","transform_values!"})r.method("Hash",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);require_block(b);std::string_view o=op;bool mut=ends(o,"!"),keys=starts(o,"transform_keys");if(mut)mutable_object(a);auto rows=hmap(a);auto out=Value::hash();for(auto& [key,v]:rows){auto changed=yielded(c,b,{keys?key:v});hash_set(out,keys?changed:key,keys?v:changed);}if(mut){a.hash_items()=out.hash_items();return a;}return out;});
    methods(r,"Hash",{"slice"},[](NativeContext& c,const Value& a,const Args& x,const Value&){auto h=Value::hash();for(auto& key:x){c.tick();if(auto found=key_index(a,key))hash_set(h,key,hmap(a)[*found].second);}return h;});
    methods(r,"Hash",{"except"},[](NativeContext& c,const Value& a,const Args& x,const Value&){auto h=Value::hash(hmap(a));for(auto& key:x){c.tick();if(auto found=key_index(h,key))h.hash_items().erase(h.hash_items().begin()+static_cast<std::ptrdiff_t>(*found));}return h;});
    for(auto op:{"assoc","rassoc"})r.method("Hash",op,[op](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);bool key=std::string_view(op)=="assoc";for(auto& [k,v]:hmap(a)){c.tick();if(eq(key?k:v,x[0]))return av({k,v});}return Value{};});
    methods(r,"Hash",{"dig"},[](NativeContext& c,const Value& a,const Args& x,const Value&){if(x.empty())error("ArgumentError","dig expects key");auto v=lookup_hash(c,a,x[0]);if(nil(v)||x.size()==1)return v;return c.invoke(v,"dig",Args(x.begin()+1,x.end()));});
    methods(r,"Hash",{"count"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0,1);if(x.empty()&&nil(b))return iv(sized(hmap(a).size()));I n=0;auto rows=hmap(a);for(auto& [k,v]:rows){auto pair=av({k,v});if(x.empty()?yielded(c,b,{pair}).truthy():eq(pair,x[0]))++n;}return iv(n);});
}
inline Args range_values(NativeContext& c,const Value& a,std::size_t stop=std::numeric_limits<std::size_t>::max()){
    auto o=a.ptr();auto lo=o->first,hi=o->last;
    if(!lo.is_int()||(!nil(hi)&&!hi.is_int()))error("TypeError","only Integer ranges are enumerable in Lazuli");
    if(nil(hi)&&stop==std::numeric_limits<std::size_t>::max())error("RangeError","cannot materialize endless range");
    auto current=lo.as_bigint();auto end=nil(hi)?BigInt{}:hi.as_bigint();Args out;
    while(out.size()<stop&&(nil(hi)||(o->exclusive?current<end:current<=end))){c.tick();bounded(c,out.size()+1);out.push_back(bi(c,current));current+=BigInt(1);}return out;
}
inline bool range_contains(NativeContext& c,const Value& a,const Value& item){
    auto o=a.ptr();if(!nil(o->first)){auto cmp=c.invoke(o->first,"<=>",{item});if(nil(cmp)||integer(cmp)>0)return false;}
    if(!nil(o->last)){auto cmp=c.invoke(item,"<=>",{o->last});if(nil(cmp)||integer(cmp)>0||o->exclusive&&integer(cmp)==0)return false;}return true;
}
inline void install_range(Registry& r){
    methods(r,"Class:Range",{"new"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,2,3);if(!nil(x[0])&&!nil(x[1])&&nil(c.invoke(x[0],"<=>",{x[1]})))error("ArgumentError","bad value for range");return Value::range(x[0],x[1],x.size()==3&&x[2].truthy());});
    methods(r,"Range",{"begin"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a.ptr()->first;});
    methods(r,"Range",{"end"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a.ptr()->last;});
    methods(r,"Range",{"exclude_end?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.ptr()->exclusive);});
    methods(r,"Range",{"cover?","==="},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);if(x[0].is_range())error("NotImplementedError","Range#cover?(Range) isn't implemented");return bv(range_contains(c,a,x[0]));});
    methods(r,"Range",{"include?","member?"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return bv(range_contains(c,a,x[0]));});
    methods(r,"Range",{"size"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);auto o=a.ptr();if(nil(o->first)||nil(o->last))return fv(std::numeric_limits<double>::infinity());if(!o->first.is_int()||!o->last.is_int())return Value{};auto n=o->last.as_bigint()-o->first.as_bigint()+BigInt(o->exclusive?0:1);return n.sign()<0?zero():bi(c,n);});
    methods(r,"Range",{"to_a","entries"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0);return av(range_values(c,a));});
    methods(r,"Range",{"first"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);if(nil(a.ptr()->first))error("RangeError","cannot get first of beginless range");return x.empty()?a.ptr()->first:av(range_values(c,a,count(integer(x[0]))));});
    methods(r,"Range",{"last"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,0,1);if(nil(a.ptr()->last))error("RangeError","cannot get last of endless range");if(x.empty())return a.ptr()->last;auto n=count(integer(x[0]));auto vals=range_values(c,a);if(vals.size()>n)vals.erase(vals.begin(),vals.end()-static_cast<std::ptrdiff_t>(n));return av(vals);});
    for(auto op:{"each","step"})r.method("Range",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0,std::string_view(op)=="step"?1:0);require_block(b);auto o=a.ptr();if(!o->first.is_int()||(!nil(o->last)&&!o->last.is_int()))error("TypeError","only Integer ranges are enumerable");auto step=x.empty()?BigInt(1):x[0].as_bigint();if(step.sign()<=0)error("ArgumentError","step must be positive");for(auto i=o->first.as_bigint(),end=nil(o->last)?BigInt{}:o->last.as_bigint();nil(o->last)||(o->exclusive?i<end:i<=end);i+=step)yielded(c,b,{bi(c,i)});return a;});
    for(auto op:{"map","collect","select","filter","reject","take","drop","count","sum","inject","reduce","all?","any?","none?","one?","find","detect","min","max","minmax","each_with_index"})
        r.method("Range",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){auto v=std::string_view(op)=="take"&&x.size()==1?range_values(c,a,count(integer(x[0]))):range_values(c,a);return c.invoke(av(v),op,x,b);});
}
} // namespace core_detail
namespace core_detail {
inline void puts_value(NativeContext& c,const Value& v,std::set<const Object*>& stack){
    if(v.is_array()){
        auto ptr=v.ptr().get();if(!stack.insert(ptr).second){c.emit("[...]\n");return;}
        if(stack.size()>c.limits().max_depth)error("SystemStackError","recursive puts depth exceeded");
        auto values=arr(v);for(const auto& item:values){c.tick();puts_value(c,item,stack);}stack.erase(ptr);return;
    }
    auto s=v.to_s();c.emit(s);if(s.empty()||s.back()!='\n')c.emit("\n");
}
inline Value duplicate(const Value& v,bool clone){
    if(!v.is_object()||v.is_symbol())return v;
    if(v.is_class()||v.is_proc())error("NotImplementedError","duplicating Class/Module or Proc is not implemented");
    auto o=v.ptr();auto out=make_object(o->kind,o->name,o->text);auto p=out.ptr();
    p->flags=o->flags;p->items=o->items;p->entries=o->entries;p->first=o->first;p->last=o->last;p->exclusive=o->exclusive;p->lambda=o->lambda;p->ivars=o->ivars;p->payload=o->payload;
    p->frozen=clone&&o->frozen;return out;
}
inline std::string sprintf_values(NativeContext& c,std::string_view f,const Args& args){
    std::string out;std::size_t arg=0;
    for(std::size_t i=0;i<f.size();++i){
        c.tick();if(f[i]!='%'){out+=f[i];continue;}if(++i==f.size())error("ArgumentError","incomplete format specifier");
        if(f[i]=='%'){out+='%';continue;}bool left=false,zero_pad=false,plus=false,space_sign=false,alternate=false;
        while(i<f.size()){switch(f[i]){case '-':left=true;break;case '0':zero_pad=true;break;case '+':plus=true;break;case ' ':space_sign=true;break;case '#':alternate=true;break;default:goto flags_done;}++i;}
        flags_done:
        std::size_t width=0,precision=0;bool prec=false;
        auto get_number=[&](std::size_t& n){while(i<f.size()&&f[i]>='0'&&f[i]<='9'){n=n*10+static_cast<unsigned>(f[i++]-'0');if(n>collection_limit)error("RangeError","format width exceeds limit");}};
        get_number(width);
        if(i<f.size()&&f[i]=='.'){prec=true;++i;get_number(precision);}
        if(i==f.size())error("ArgumentError","incomplete format specifier");
        if(arg>=args.size())error("ArgumentError","too few arguments for format");auto v=args[arg++];char type=f[i];std::string value;
        if(type=='s'||type=='p'){
            value=type=='p'?v.inspect():v.to_s();if(prec&&value.size()>precision)value.resize(precision);
        }else if(type=='c'){
            if(v.is_int())value=utf8(v.as_int());else{auto& s=str(v);auto off=offsets(s);if(off.size()!=2)error("ArgumentError","%c requires a character");value=s;}
        }else if(type=='d'||type=='i'||type=='u'||type=='b'||type=='B'||type=='o'||type=='x'||type=='X'){
            BigInt n=v.is_int()?v.as_bigint():v.is_float()?truncate_big(v.as_double()):parse_int(c,str(v),0,true).as_bigint();
            unsigned base=type=='b'||type=='B'?2:type=='o'?8:type=='x'||type=='X'?16:10;
            if(base!=10&&n.sign()<0)error("NotImplementedError","negative nondecimal format not implemented");
            auto digits=n.abs().to_string(base);
            if(type=='X'||type=='B')for(auto& ch:digits)if(ch>='a'&&ch<='f')ch=static_cast<char>(ch-'a'+'A');
            if(prec&&precision>digits.size())digits.insert(0,precision-digits.size(),'0');
            if(n.sign()<0)value="-";else if(plus)value="+";else if(space_sign)value=" ";
            if(alternate&&base!=10&&!n.is_zero())value+=base==2?(type=='B'?"0B":"0b"):base==8?"0":type=='X'?"0X":"0x";
            if(zero_pad&&!left&&!prec&&width>value.size()+digits.size())digits.insert(0,width-value.size()-digits.size(),'0');
            value+=digits;
        }else if(type=='f'||type=='F'||type=='e'||type=='E'||type=='g'||type=='G'){
            if(precision>308)error("RangeError","format precision exceeds limit");std::ostringstream stream;stream.imbue(std::locale::classic());if(plus)stream<<std::showpos;if(alternate)stream<<std::showpoint;if(type=='F'||type=='E'||type=='G')stream<<std::uppercase;
            if(type=='f'||type=='F')stream<<std::fixed;else if(type=='e'||type=='E')stream<<std::scientific;
            stream<<std::setprecision(static_cast<int>(prec?precision:6))<<real(v);value=stream.str();if(space_sign&&!plus&&real(v)>=0)value.insert(value.begin(),' ');
            if(zero_pad&&!left&&width>value.size())value.insert(!value.empty()&&(value[0]=='-'||value[0]=='+'||value[0]==' ')?1:0,width-value.size(),'0');
        }else error("NotImplementedError","unsupported format conversion: "+std::string(1,type));
        if(width>value.size()){
            if(left)value.append(width-value.size(),' ');else value.insert(0,width-value.size(),' ');
        }
        append_checked(out,value);bounded(c,out.size());
    }
    bounded(c,out.size());return out;
}
inline void install_object_kernel(Registry& r){
    methods(r,"Object",{"to_s"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.to_s());});
    methods(r,"Object",{"inspect"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.inspect());});
    methods(r,"Object",{"=="},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);return bv(eq(a,x[0]));});
    methods(r,"Object",{"!="},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return bv(!c.invoke(a,"==",x).truthy());});
    methods(r,"Object",{"==="},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return c.invoke(a,"==",x);});
    for(auto cls:{"Class","Module"})methods(r,cls,{"==="},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return c.invoke(x[0],"is_a?",{a});});
    methods(r,"Object",{"eql?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);return bv(a.eql(x[0]));});
    methods(r,"Object",{"equal?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);auto& b=x[0];if(a.is_symbol()&&b.is_symbol())return bv(a.eql(b));if(a.is_object()||b.is_object())return bv(a.is_object()&&b.is_object()&&a.ptr()==b.ptr());return bv(a.eql(b));});
    methods(r,"Object",{"<=>"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);return eq(a,x[0])?zero():Value{};});
    methods(r,"Object",{"!"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(!a.truthy());});
    methods(r,"Object",{"nil?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(nil(a));});
    methods(r,"Object",{"freeze"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);a.freeze();return a;});
    methods(r,"Object",{"frozen?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.frozen());});
    methods(r,"Object",{"dup"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return duplicate(a,false);});
    methods(r,"Object",{"clone"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return duplicate(a,true);});
    methods(r,"Object",{"tap"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);yielded(c,b,{a});return a;});
    methods(r,"Object",{"then","yield_self"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,0);return yielded(c,b,{a});});
    methods(r,"Object",{"send","__send__","public_send"},[](NativeContext& c,const Value& a,const Args& x,const Value& b){if(x.empty())error("ArgumentError","method name required");return c.invoke(a,name(x[0]),Args(x.begin()+1,x.end()),b);});
    methods(r,"Object",{"hash"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(static_cast<I>(std::hash<std::string>{}(a.inspect())));});
    methods(r,"NilClass",{"to_i"},[](NativeContext&,const Value&,const Args& x,const Value&){args_arity(x,0);return zero();});
    methods(r,"NilClass",{"to_f"},[](NativeContext&,const Value&,const Args& x,const Value&){args_arity(x,0);return fv(0.0);});
    methods(r,"NilClass",{"to_a"},[](NativeContext&,const Value&,const Args& x,const Value&){args_arity(x,0);return av();});
    methods(r,"NilClass",{"to_h"},[](NativeContext&,const Value&,const Args& x,const Value&){args_arity(x,0);return Value::hash();});
    for(auto cls:{"TrueClass","FalseClass","NilClass"})for(auto op:{"&","|","^"})
        r.method(cls,op,[op](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);auto l=a.truthy(),right=x[0].truthy();std::string_view o=op;return bv(o=="&"?l&&right:o=="|"?l||right:l!=right);});
    methods(r,"Symbol",{"to_s","id2name","name"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.as_string());});
    methods(r,"Symbol",{"to_sym","intern"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return a;});
    methods(r,"Symbol",{"<=>"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);if(!x[0].is_symbol())return Value{};auto cmp=a.as_string().compare(x[0].as_string());return iv(cmp<0?-1:cmp>0?1:0);});
    methods(r,"Symbol",{"length","size"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(sized(offsets(a.as_string()).size()-1));});
    methods(r,"Symbol",{"empty?"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.as_string().empty());});
    for(auto op:{"upcase","downcase","capitalize","swapcase"})r.method("Symbol",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return Value::symbol(case_ascii(a.as_string(),op));});
    methods(r,"Class:String",{"new"},[](NativeContext&,const Value&,const Args& x,const Value&){args_arity(x,0,1);return sv(x.empty()?"":str(x[0]));});
    methods(r,"Class:Exception",{"new","exception"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0,1);return Value::exception(a.ptr()->name,x.empty()?a.ptr()->name:x[0].to_s());});
    methods(r,"Exception",{"message","to_s"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.ptr()->text);});
    methods(r,"Exception",{"exception"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0,1);return x.empty()||x[0].is_object()&&x[0].ptr()==a.ptr()?a:Value::exception(a.class_name(),x[0].to_s());});
    globals(r,{"puts"},[](NativeContext& c,const Value&,const Args& x,const Value&){if(x.empty())c.emit("\n");else{std::set<const Object*> stack;for(auto& v:x)puts_value(c,v,stack);}return Value{};});
    globals(r,{"print"},[](NativeContext& c,const Value&,const Args& x,const Value&){for(auto& v:x){c.tick();c.emit(v.to_s());}return Value{};});
    globals(r,{"p"},[](NativeContext& c,const Value&,const Args& x,const Value&){for(auto& v:x){c.tick();c.emit(v.inspect());c.emit("\n");}return x.empty()?Value{}:x.size()==1?x[0]:av(x);});
    globals(r,{"warn"},[](NativeContext& c,const Value&,const Args& x,const Value&){std::set<const Object*> stack;for(auto& v:x)puts_value(c,v,stack);return Value{};});
    globals(r,{"raise","fail"},[](NativeContext&,const Value&,const Args& x,const Value&)->Value{
        args_arity(x,0,2);if(x.empty())error("RuntimeError","");
        auto v=x[0];if(v.is_object()&&v.ptr()->kind==ObjectKind::Exception){error(v.class_name(),x.size()==2?x[1].to_s():v.ptr()->text);}
        if(v.is_class())error(v.ptr()->name,x.size()==2?x[1].to_s():v.ptr()->name);
        if(v.is_string()&&x.size()==1)error("RuntimeError",str(v));error("TypeError","exception class/object expected");
    });
    globals(r,{"require"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,1);return bv(c.require(str(x[0])));});
    globals(r,{"Integer"},[](NativeContext& c,const Value&,const Args& x,const Value&){
        args_arity(x,1,2);auto& v=x[0];if(v.is_string())return parse_int(c,str(v),x.size()==2?integer(x[1]):0,true);if(x.size()==2)error("ArgumentError","base specified for non-string value");
        if(v.is_int())return v;if(v.is_float())return bi(c,truncate_big(v.as_double()));if(nil(v))error("TypeError","can't convert nil into Integer");
        try{auto out=c.invoke(v,"to_int");if(out.is_int())return out;error("TypeError","to_int did not return Integer");}catch(const Error& e){if(e.ruby_class!="NoMethodError")throw;}
        auto out=c.invoke(v,"to_i");if(!out.is_int())error("TypeError","to_i did not return Integer");return out;
    });
    globals(r,{"Float"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,1);auto v=x[0];if(number(v))return fv(real(v));if(v.is_string())return fv(parse_float(str(v),true));if(nil(v))error("TypeError","can't convert nil into Float");auto out=c.invoke(v,"to_f");if(!out.is_float())error("TypeError","to_f did not return Float");return out;});
    globals(r,{"String"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,1);if(x[0].is_string())return x[0];try{auto out=c.invoke(x[0],"to_str");if(out.is_string())return out;if(!nil(out))error("TypeError","to_str did not return String");}catch(const Error& e){if(e.ruby_class!="NoMethodError")throw;}auto out=c.invoke(x[0],"to_s");if(!out.is_string())error("TypeError","to_s did not return String");return out;});
    globals(r,{"Array"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,1);if(nil(x[0]))return av();if(x[0].is_array())return x[0];for(auto method:{"to_ary","to_a"})try{auto v=c.invoke(x[0],method);if(v.is_array())return v;if(!nil(v))error("TypeError","array conversion returned non-Array");}catch(const Error& e){if(e.ruby_class!="NoMethodError")throw;}return av(x);});
    globals(r,{"Hash"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,1);if(nil(x[0])||x[0].is_array()&&arr(x[0]).empty())return Value::hash();if(x[0].is_hash())return x[0];auto v=c.invoke(x[0],"to_hash");if(!v.is_hash())error("TypeError","to_hash did not return Hash");return v;});
    globals(r,{"loop"},[](NativeContext& c,const Value&,const Args& x,const Value& b)->Value{args_arity(x,0);require_block(b);for(;;)try{yielded(c,b,{});}catch(const Error& e){if(e.ruby_class=="StopIteration")return {};throw;}});
    globals(r,{"sprintf","format"},[](NativeContext& c,const Value&,const Args& x,const Value&){if(x.empty())error("ArgumentError","format string required");return sv(sprintf_values(c,str(x[0]),Args(x.begin()+1,x.end())));});
    globals(r,{"printf"},[](NativeContext& c,const Value&,const Args& x,const Value&){if(x.empty())error("ArgumentError","format string required");c.emit(sprintf_values(c,str(x[0]),Args(x.begin()+1,x.end())));return Value{};});
    methods(r,"String",{"%"},[](NativeContext& c,const Value& a,const Args& x,const Value&){args_arity(x,1);return sv(sprintf_values(c,str(a),x[0].is_array()?arr(x[0]):x));});
    r.constant("GC",Value::class_ref("GC",true));methods(r,"Class:GC",{"start"},[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,0);c.collect_garbage();return Value{};});
}
} // namespace core_detail
namespace core_detail {
namespace regex_detail {
// Ordered Thompson automaton. States are memoized by (instruction,input
// offset); there are no backreferences/lookaround in this tier, so a failed
// state cannot become successful through different capture histories.
struct ClassPart{std::uint32_t lo{},hi{};char category{};bool invert{};};
enum class Kind {Empty,Literal,Any,Set,BeginLine,EndLine,BeginText,EndText,EndTextOrLF,Boundary,NotBoundary,Seq,Alt,Group,Repeat};
struct Node {Kind kind{Kind::Empty};std::uint32_t ch{};std::vector<ClassPart> set;bool negate{},greedy{true};std::size_t group{},lo{},hi{};std::vector<Node> children;};
inline constexpr std::size_t infinity=std::numeric_limits<std::size_t>::max();
inline std::vector<std::uint32_t> scalars(std::string_view s){auto off=offsets(s);std::vector<std::uint32_t> out;for(std::size_t i=0;i+1<off.size();++i)out.push_back(codepoint(s.substr(off[i],off[i+1]-off[i])));return out;}
inline std::uint32_t fold(std::uint32_t ch){return ch>='A'&&ch<='Z'?ch-'A'+'a':ch;}
inline bool word(std::uint32_t ch){return ch=='_'||ch>='0'&&ch<='9'||ch>='a'&&ch<='z'||ch>='A'&&ch<='Z';}
class Parser {
    std::vector<std::uint32_t> p_;std::size_t at_{},groups_{},depth_{};bool extended_{};
    std::uint32_t peek()const{return at_<p_.size()?p_[at_]:UINT32_MAX;}
    std::uint32_t take(){if(at_==p_.size())error("RegexpError","unexpected end of pattern");return p_[at_++];}
    bool accept(std::uint32_t ch){if(peek()!=ch)return false;++at_;return true;}
    void skip(){
        if(!extended_)return;
        while(at_<p_.size()){auto c=peek();if(c<128&&space(static_cast<unsigned char>(c)))++at_;else if(c=='#'){while(at_<p_.size()&&peek()!='\n')++at_;}else break;}
    }
    ClassPart escape(bool cls,Node* anchor=nullptr){
        auto ch=take();if(ch>127)return {ch,ch,0,false};
        switch(ch){
        case 'd':case 'D':case 's':case 'S':case 'w':case 'W':case 'h':case 'H':return {0,0,static_cast<char>(fold(ch)),ch>='A'&&ch<='Z'};
        case 'n':return {10,10};case 'r':return {13,13};case 't':return {9,9};case 'v':return {11,11};case 'f':return {12,12};case 'a':return {7,7};case 'e':return {27,27};
        case 'b':if(cls)return {8,8};if(anchor){anchor->kind=Kind::Boundary;return {};}break;
        case 'B':if(!cls&&anchor){anchor->kind=Kind::NotBoundary;return {};}break;
        case 'A':case 'z':case 'Z':if(!cls&&anchor){anchor->kind=ch=='A'?Kind::BeginText:ch=='z'?Kind::EndText:Kind::EndTextOrLF;return {};}break;
        case 'x':case 'u':{
            std::uint32_t value=0;int width=ch=='x'?2:4;for(int i=0;i<width;++i){auto next=take();auto d=next<128?digit(static_cast<unsigned char>(next)):-1;if(d<0||d>=16)error("RegexpError","invalid hex escape");value=(value<<4)|static_cast<unsigned>(d);}if(value>=0xd800&&value<=0xdfff)error("RegexpError","invalid Unicode escape");return {value,value};}
        default:
            if(ch>='0'&&ch<='9'||ch=='p'||ch=='P'||ch=='k'||ch=='g'||ch=='R'||ch=='X')error("NotImplementedError","Regexp backreference, property, or complex escape unsupported");
            if(ch>='A'&&ch<='Z'||ch>='a'&&ch<='z')error("NotImplementedError","unrecognized regexp escape");
            return {ch,ch};
        }
        error("NotImplementedError","Regexp escape unsupported in character class");
    }
    Node atom(){
        skip();auto ch=take();Node n;
        if(ch=='('){
            bool capture=true;if(accept('?')){if(!accept(':'))error("NotImplementedError","Regexp lookaround and special groups unsupported");capture=false;}
            std::size_t g=0;if(capture){g=++groups_;if(g>32)error("RegexpError","too many capture groups");}
            if(++depth_>64)error("RegexpError","regexp nesting limit");auto body=alternation();--depth_;skip();if(!accept(')'))error("RegexpError","unclosed group");
            if(!capture)return body;n.kind=Kind::Group;n.group=g;n.children.push_back(std::move(body));return n;
        }
        if(ch=='['){
            n.kind=Kind::Set;n.negate=accept('^');bool first=true;
            while(peek()!=UINT32_MAX&&(first||peek()!=']')){
                first=false;
                if(peek()=='['||peek()=='&')error("NotImplementedError","nested POSIX or intersected character classes unsupported");
                auto item=[&](){auto c=take();return c=='\\'?escape(true):ClassPart{c,c};};
                auto a=item();if(!a.category&&peek()=='-'&&at_+1<p_.size()&&p_[at_+1]!=']'){
                    ++at_;auto b=item();if(b.category||b.lo<a.lo)error("RegexpError","invalid character range");a.hi=b.lo;
                }n.set.push_back(a);
            }
            if(!accept(']'))error("RegexpError","unclosed character class");return n;
        }
        if(ch=='\\'){auto item=escape(false,&n);if(n.kind!=Kind::Empty)return n;if(item.category){n.kind=Kind::Set;n.set.push_back(item);}else{n.kind=Kind::Literal;n.ch=item.lo;}return n;}
        if(ch=='.')n.kind=Kind::Any;else if(ch=='^')n.kind=Kind::BeginLine;else if(ch=='$')n.kind=Kind::EndLine;
        else if(ch=='*'||ch=='+'||ch=='?'||ch=='{'||ch=='}'||ch==')'||ch=='|')error("RegexpError","unexpected metacharacter");
        else{n.kind=Kind::Literal;n.ch=ch;}return n;
    }
    std::size_t decimal(){
        std::size_t n=0;if(peek()<'0'||peek()>'9')error("RegexpError","expected repetition count");
        while(peek()>='0'&&peek()<='9'){n=n*10+take()-'0';if(n>512)error("RegexpError","repetition count exceeds 512");}return n;
    }
    Node repeat(){
        auto base=atom();skip();std::size_t lo=0,hi=0;
        if(accept('*')){lo=0;hi=infinity;}else if(accept('+')){lo=1;hi=infinity;}else if(accept('?')){lo=0;hi=1;}
        else if(accept('{')){lo=decimal();hi=lo;if(accept(','))hi=peek()=='}'?infinity:decimal();if(!accept('}')||(hi!=infinity&&hi<lo))error("RegexpError","invalid repeat interval");}
        else return base;
        Node n;n.kind=Kind::Repeat;n.lo=lo;n.hi=hi;n.greedy=!accept('?');if(peek()=='+')error("NotImplementedError","possessive quantifier unsupported");n.children.push_back(std::move(base));return n;
    }
    Node sequence(){
        Node n;n.kind=Kind::Seq;skip();
        while(peek()!=UINT32_MAX&&peek()!=')'&&peek()!='|'){n.children.push_back(repeat());skip();}
        if(n.children.empty())return Node{};if(n.children.size()==1)return std::move(n.children[0]);return n;
    }
    Node alternation(){
        auto base=sequence();if(!accept('|'))return base;
        Node n;n.kind=Kind::Alt;n.children.push_back(std::move(base));do{n.children.push_back(sequence());}while(accept('|'));return n;
    }
public:
    explicit Parser(std::string_view p,bool extended):p_(scalars(p)),extended_(extended){if(p_.size()>1024)error("RegexpError","pattern exceeds 1024 characters");}
    std::pair<Node,std::size_t> parse(){auto root=alternation();skip();if(at_!=p_.size())error("RegexpError","unexpected closing parenthesis");return {std::move(root),groups_};}
};
enum class Op{Literal,Any,Set,BeginLine,EndLine,BeginText,EndText,EndTextOrLF,Boundary,NotBoundary,Split,Save,Match};
struct Inst{Op op;std::size_t next{},alt{},slot{};std::uint32_t ch{};std::vector<ClassPart> set;bool negate{};};
struct Program{std::vector<Inst> code;std::size_t start{},groups{};bool insensitive{},dotall{};};
class Compiler{
    NativeContext& c_;Program p_;
    std::size_t add(Inst i){c_.tick();if(p_.code.size()>=8192||p_.code.size()>=c_.limits().max_collection)error("RegexpError","regexp instruction limit");p_.code.push_back(std::move(i));return p_.code.size()-1;}
    std::size_t emit(const Node& n,std::size_t next){
        switch(n.kind){
        case Kind::Empty:return next;
        case Kind::Seq:{for(auto i=n.children.rbegin();i!=n.children.rend();++i)next=emit(*i,next);return next;}
        case Kind::Alt:{auto result=emit(n.children.back(),next);for(std::size_t i=n.children.size()-1;i>0;--i){auto lhs=emit(n.children[i-1],next);result=add(Inst{Op::Split,lhs,result});}return result;}
        case Kind::Group:{auto finish=add(Inst{Op::Save,next,0,n.group*2+1});auto body=emit(n.children[0],finish);return add(Inst{Op::Save,body,0,n.group*2});}
        case Kind::Repeat:{
            if(n.hi==infinity){auto branch=add(Inst{Op::Split,0,0});auto body=emit(n.children[0],branch);p_.code[branch].next=n.greedy?body:next;p_.code[branch].alt=n.greedy?next:body;next=branch;}
            else for(std::size_t i=n.lo;i<n.hi;++i){auto body=emit(n.children[0],next);next=add(Inst{Op::Split,n.greedy?body:next,n.greedy?next:body});}
            for(std::size_t i=0;i<n.lo;++i)next=emit(n.children[0],next);return next;
        }
        default:break;
        }
        Inst inst{Op::Literal,next};inst.ch=n.ch;inst.set=n.set;inst.negate=n.negate;
        switch(n.kind){case Kind::Literal:inst.op=Op::Literal;break;case Kind::Any:inst.op=Op::Any;break;case Kind::Set:inst.op=Op::Set;break;
        case Kind::BeginLine:inst.op=Op::BeginLine;break;case Kind::EndLine:inst.op=Op::EndLine;break;case Kind::BeginText:inst.op=Op::BeginText;break;
        case Kind::EndText:inst.op=Op::EndText;break;case Kind::EndTextOrLF:inst.op=Op::EndTextOrLF;break;case Kind::Boundary:inst.op=Op::Boundary;break;
        case Kind::NotBoundary:inst.op=Op::NotBoundary;break;default:error("RegexpError","invalid regexp node");}return add(std::move(inst));
    }
public:
    explicit Compiler(NativeContext& c):c_(c){}
    Program compile(std::string_view pattern,std::string_view flags){
        bool extended=false;for(char f:flags){if(f=='i')p_.insensitive=true;else if(f=='m')p_.dotall=true;else if(f=='x')extended=true;else if(f!='u')error("NotImplementedError","regexp encoding or option unsupported");}
        auto [tree,groups]=Parser(pattern,extended).parse();p_.groups=groups;
        auto match=add(Inst{Op::Match});auto save_end=add(Inst{Op::Save,match,0,1});auto root=emit(tree,save_end);
        p_.start=add(Inst{Op::Save,root,0,0});return std::move(p_);
    }
};
inline bool set_match(const Inst& inst,std::uint32_t ch,bool insensitive){
    if(insensitive&&ch>=128)error("NotImplementedError","Unicode regexp case-folding not implemented");
    bool found=false;for(auto piece:inst.set){bool yes=false;
        if(piece.category){switch(piece.category){case 'w':yes=word(ch);break;case 'd':yes=ch>='0'&&ch<='9';break;case 's':yes=ch<128&&space(static_cast<unsigned char>(ch));break;
            case 'h':yes=ch<128&&digit(static_cast<unsigned char>(ch))>=0&&digit(static_cast<unsigned char>(ch))<16;break;}if(piece.invert)yes=!yes;}
        else {yes=piece.lo<=ch&&ch<=piece.hi;if(insensitive&&!yes){if(ch>='a'&&ch<='z')yes=piece.lo<=ch-32&&ch-32<=piece.hi;else if(ch>='A'&&ch<='Z')yes=piece.lo<=ch+32&&ch+32<=piece.hi;}}
        found=found||yes;
    }return inst.negate?!found:found;
}
struct Match {std::vector<std::size_t> caps;};
class Search{
    NativeContext& c_;Program p_;std::vector<std::uint32_t> text_;std::vector<std::size_t> offsets_;
public:
    Search(NativeContext& c,const Value& regex,std::string_view text):c_(c),p_(Compiler(c).compile(regex.ptr()->text,regex.ptr()->flags)),text_(scalars(text)),offsets_(offsets(text)){}
    std::size_t chars()const noexcept{return text_.size();}
    std::size_t byte(std::size_t n)const{return offsets_.at(n);}
    std::optional<Match> find(std::size_t from=0){
        if(p_.insensitive&&std::any_of(text_.begin(),text_.end(),[](auto cp){return cp>=128;}))error("NotImplementedError","Unicode regexp case-folding not implemented");
        auto n=text_.size();if(from>n)return std::nullopt;
        if(n+1>4000000/std::max<std::size_t>(1,p_.code.size()))error("RegexpError","regexp state budget exceeded");
        std::vector<unsigned char> seen((n+1)*p_.code.size());
        struct State{std::size_t pc,pos;std::vector<std::size_t> caps;};std::vector<State> stack;auto key=[&](std::size_t pc,std::size_t pos){return pos*p_.code.size()+pc;};
        for(std::size_t start=from;start<=n;++start){
            stack.push_back({p_.start,start,std::vector<std::size_t>(2*(p_.groups+1),infinity)});
            while(!stack.empty()){
                c_.tick();auto state=std::move(stack.back());stack.pop_back();auto& pos=state.pos;
                if(seen[key(state.pc,pos)])continue;seen[key(state.pc,pos)]=1;
                auto& inst=p_.code[state.pc];bool yes=false,consume=false;auto ch=pos<n?text_[pos]:UINT32_MAX;
                switch(inst.op){
                case Op::Match:return Match{std::move(state.caps)};
                case Op::Split:{if(stack.size()>=std::min<std::size_t>(8192,c_.limits().max_stack))error("RegexpError","regexp backtrack stack limit");auto alt=state;alt.pc=inst.alt;stack.push_back(std::move(alt));yes=true;break;}
                case Op::Save:state.caps.at(inst.slot)=pos;yes=true;break;
                case Op::Literal:if(p_.insensitive&&inst.ch>=128)error("NotImplementedError","Unicode regexp case-folding not implemented");yes=pos<n&&(p_.insensitive?fold(ch)==fold(inst.ch):ch==inst.ch);consume=true;break;
                case Op::Any:yes=pos<n&&(p_.dotall||ch!='\n');consume=true;break;
                case Op::Set:yes=pos<n&&set_match(inst,ch,p_.insensitive);consume=true;break;
                case Op::BeginLine:yes=pos==0||text_[pos-1]=='\n';break;
                case Op::EndLine:yes=pos==n||ch=='\n';break;
                case Op::BeginText:yes=pos==0;break;case Op::EndText:yes=pos==n;break;case Op::EndTextOrLF:yes=pos==n||pos+1==n&&ch=='\n';break;
                case Op::Boundary:case Op::NotBoundary:{auto boundary=(pos>0&&word(text_[pos-1]))!=(pos<n&&word(ch));yes=inst.op==Op::Boundary?boundary:!boundary;break;}
                }
                if(yes){state.pc=inst.next;if(consume)++pos;stack.push_back(std::move(state));}
            }
        }
        return std::nullopt;
    }
    Value data(std::string_view source,const Value& regex,const Match& match){
        auto value=Value::instance("MatchData");value.ptr()->first=sv(std::string(source));value.ptr()->last=regex;
        for(std::size_t i=0;i<match.caps.size();i+=2){auto a=match.caps[i],b=match.caps[i+1];
            if(a==infinity||b==infinity){value.ptr()->items.push_back({});value.ptr()->entries.push_back({iv(sized(i/2)),av({Value{},Value{}})});}
            else {value.ptr()->items.push_back(sv(std::string(source.substr(byte(a),byte(b)-byte(a)))));value.ptr()->entries.push_back({iv(sized(i/2)),av({iv(sized(a)),iv(sized(b))})});}}
        return value;
    }
};
inline Value regex(const Value& v){if(v.is_object()&&v.ptr()->kind==ObjectKind::Regex)return v;if(v.is_string())return Value::regex(v.as_string());error("TypeError","expected Regexp or String");}
inline Value search(NativeContext& c,const Value& rx,const Value& text,I pos=0){
    auto s=str(text);Search find(c,rx,s);auto p=index(pos,find.chars(),true);if(!p)return {};auto match=find.find(*p);return match?find.data(s,rx,*match):Value{};
}
inline Value match_method(NativeContext& c,const Value& rx,const Value& text,const Args& args,const Value& block,std::string_view op){
    auto result=search(c,rx,text,args.size()==2?integer(args[1]):0);
    if(op=="=~")return nil(result)?Value{}:result.ptr()->entries.front().second.array_items()[0];
    if(op=="!~")return bv(nil(result));if(op=="match?"||op=="===")return bv(!nil(result));
    return !nil(result)&&!nil(block)?yielded(c,block,{result}):result;
}
inline std::string replacement(std::string_view pattern,std::string_view source,Search& engine,const Match& match){
    std::string result;auto capture=[&](std::size_t group){if(group*2+1<match.caps.size()&&match.caps[group*2]!=infinity&&match.caps[group*2+1]!=infinity){auto a=engine.byte(match.caps[group*2]),b=engine.byte(match.caps[group*2+1]);append_checked(result,source.substr(a,b-a));}};
    for(std::size_t i=0;i<pattern.size();++i){auto ch=pattern[i];if(ch!='\\'||i+1==pattern.size()){result+=ch;continue;}ch=pattern[++i];if(ch=='&'||ch=='0')capture(0);else if(ch>='1'&&ch<='9')capture(ch-'0');else if(ch=='`')append_checked(result,source.substr(0,engine.byte(match.caps[0])));else if(ch=='\'')append_checked(result,source.substr(engine.byte(match.caps[1])));else if(ch=='\\')result+='\\';else{result+='\\';result+=ch;}}
    return result;
}
inline Args split_regex(NativeContext& c,std::string_view source,const Value& rx,I limit){
    Args out;if(source.empty())return out;if(limit==1)return {sv(std::string(source))};
    Search engine(c,rx,source);std::size_t cursor=0,from=0,fields=0;
    auto push=[&](Value v){bounded(c,out.size()+1);out.push_back(std::move(v));};
    while(from<=engine.chars()){
        if(limit>0&&fields>=static_cast<std::size_t>(limit-1))break;
        auto found=engine.find(from);if(!found)break;auto a=found->caps[0],b=found->caps[1];
        // Ignore zero-length separators at same position (including initial).
        if(a==b&&a==cursor){from=b+1;continue;}
        push(sv(std::string(source.substr(engine.byte(cursor),engine.byte(a)-engine.byte(cursor)))));++fields;
        auto data=engine.data(source,rx,*found);
        for(std::size_t i=1;i<data.ptr()->items.size();++i)if(!nil(data.ptr()->items[i]))push(data.ptr()->items[i]);
        cursor=b;from=b==a?b+1:b;
    }
    push(sv(std::string(source.substr(engine.byte(cursor)))));
    if(limit==0)while(!out.empty()&&out.back().is_string()&&out.back().as_string().empty())out.pop_back();return out;
}
inline std::string substitute_regex(NativeContext& c,std::string_view source,const Value& rx,const Value& repl,const Value& block,bool all,bool& changed){
    Search engine(c,rx,source);std::string out;std::size_t cursor=0,from=0;
    while(from<=engine.chars()){
        auto match=engine.find(from);if(!match)break;changed=true;auto a=match->caps[0],b=match->caps[1];auto start=engine.byte(a),end=engine.byte(b);append_checked(out,source.substr(cursor,start-cursor));
        if(!nil(block))append_checked(out,yielded(c,block,{sv(std::string(source.substr(start,end-start)))}).to_s());
        else append_checked(out,replacement(str(repl),source,engine,*match));
        cursor=end;if(!all)break;from=b==a?b+1:b;
    }
    append_checked(out,source.substr(cursor));return out;
}
inline std::shared_ptr<Object> match_object(const Value& a){
    auto p=a.ptr();
    if(p->items.empty()||p->items.size()!=p->entries.size()||!p->first.is_string()||
       !p->last.is_object()||p->last.ptr()->kind!=ObjectKind::Regex)
        error("TypeError","invalid MatchData object");
    return p;
}
inline void install(Registry& r){
    r.method("Class:Regexp","new",[](NativeContext& c,const Value&,const Args& x,const Value&){args_arity(x,1,2);std::string pattern,flags;if(x[0].is_string())pattern=x[0].as_string();else if(x[0].is_object()&&x[0].ptr()->kind==ObjectKind::Regex){pattern=x[0].ptr()->text;flags=x[0].ptr()->flags;}else error("TypeError","expected String or Regexp");
        if(x.size()==2){flags.clear();if(x[1].is_int()){auto n=integer(x[1]);if(n&~I(7))error("NotImplementedError","Regexp option unsupported");if(n&1)flags+='i';if(n&2)flags+='x';if(n&4)flags+='m';}else if(x[1].is_string())flags=str(x[1]);else if(x[1].truthy())flags="i";}
        (void)Compiler(c).compile(pattern,flags);return Value::regex(std::move(pattern),std::move(flags));});
    for(auto [name,value]:std::initializer_list<std::pair<const char*,I>>{{"Regexp::IGNORECASE",1},{"Regexp::EXTENDED",2},{"Regexp::MULTILINE",4}})r.constant(name,iv(value));
    methods(r,"Class:Regexp",{"escape","quote"},[](NativeContext&,const Value&,const Args& x,const Value&){args_arity(x,1);std::string out;for(char ch:str(x[0])){if(std::string_view("[$^|?*+(){}.]\\# ").find(ch)!=std::string_view::npos)out+='\\';switch(ch){case '\n':out+="\\n";break;case '\r':out+="\\r";break;case '\t':out+="\\t";break;case '\f':out+="\\f";break;default:out+=ch;}}return sv(out);});
    r.method("Regexp","source",[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return sv(a.ptr()->text);});
    r.method("Regexp","options",[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);I flags=0;for(char ch:a.ptr()->flags){if(ch=='i')flags|=1;else if(ch=='x')flags|=2;else if(ch=='m')flags|=4;}return iv(flags);});
    r.method("Regexp","casefold?",[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return bv(a.ptr()->flags.find('i')!=std::string::npos);});
    for(auto op:{"match","match?","=~","!~","==="})r.method("Regexp",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1,std::string_view(op)=="match"||std::string_view(op)=="match?"?2:1);if(nil(x[0]))return std::string_view(op)=="!~"?bv(true):std::string_view(op)=="==="||std::string_view(op)=="match?"?bv(false):Value{};if(std::string_view(op)=="==="&&!x[0].is_string())return bv(false);return match_method(c,a,x[0],x,b,op);});
    for(auto op:{"match","match?","=~","!~"})r.method("String",op,[op](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1,std::string_view(op)=="match"||std::string_view(op)=="match?"?2:1);if((std::string_view(op)=="=~"||std::string_view(op)=="!~")&&x[0].is_string())error("TypeError","type mismatch: String given");return match_method(c,regex(x[0]),a,x,b,op);});
    r.method("String","scan",[](NativeContext& c,const Value& a,const Args& x,const Value& b){args_arity(x,1);auto rx=regex(x[0]);if(x[0].is_string()){std::string literal;for(char ch:str(x[0])){if(std::string_view("[$^|?*+(){}.]\\").find(ch)!=std::string_view::npos)literal+='\\';literal+=ch;}rx=Value::regex(std::move(literal));}auto source=str(a);Search engine(c,rx,source);Args result;
        for(std::size_t from=0;from<=engine.chars();){auto match=engine.find(from);if(!match)break;auto data=engine.data(source,rx,*match);auto items=data.ptr()->items;Value value=items.size()==1?items[0]:av(Args(items.begin()+1,items.end()));if(nil(b)){bounded(c,result.size()+1);result.push_back(value);}else yielded(c,b,{value});from=match->caps[1]==match->caps[0]?match->caps[1]+1:match->caps[1];}
        return nil(b)?av(result):a;});
    r.method("Class:MatchData","new",[](NativeContext&,const Value&,const Args&,const Value&)->Value{error("NoMethodError","undefined method new for MatchData");});
    methods(r,"MatchData",{"to_a"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return av(match_object(a)->items);});
    methods(r,"MatchData",{"captures"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto& i=match_object(a)->items;return av(Args(i.begin()+1,i.end()));});
    methods(r,"MatchData",{"length","size"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return iv(sized(match_object(a)->items.size()));});
    methods(r,"MatchData",{"[]"},[](NativeContext&,const Value& a,const Args& x,const Value&){return slice_array(av(match_object(a)->items),x);});
    methods(r,"MatchData",{"to_s"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return match_object(a)->items[0];});
    methods(r,"MatchData",{"string"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto v=sv(str(match_object(a)->first));v.freeze();return v;});
    methods(r,"MatchData",{"regexp"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);return match_object(a)->last;});
    for(auto op:{"begin","end","offset"})r.method("MatchData",op,[op](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,1);auto p=index(integer(x[0]),match_object(a)->entries.size());if(!p)error("IndexError","capture index out of bounds");auto both=match_object(a)->entries[*p].second;return std::string_view(op)=="offset"?av(arr(both)):arr(both)[std::string_view(op)=="begin"?0:1];});
    methods(r,"MatchData",{"pre_match"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto s=str(match_object(a)->first);auto off=offsets(s);return sv(s.substr(0,off[static_cast<std::size_t>(arr(match_object(a)->entries[0].second)[0].as_int())]));});
    methods(r,"MatchData",{"post_match"},[](NativeContext&,const Value& a,const Args& x,const Value&){args_arity(x,0);auto s=str(match_object(a)->first);auto off=offsets(s);return sv(s.substr(off[static_cast<std::size_t>(arr(match_object(a)->entries[0].second)[1].as_int())]));});
}
} // namespace regex_detail
} // namespace core_detail
inline void install_core(Registry& registry) {
    core_detail::install_object_kernel(registry);
    core_detail::install_numeric(registry);
    core_detail::install_string(registry);
    core_detail::install_string_extra(registry);
    core_detail::install_array(registry);
    core_detail::install_hash(registry);
    core_detail::install_range(registry);
    core_detail::regex_detail::install(registry);
}
} // namespace lazuli
