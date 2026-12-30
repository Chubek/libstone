#ifndef LAZULI_VALUE_HPP
#define LAZULI_VALUE_HPP
#include "BigInt.hpp"
#include <algorithm>
#include <cstdlib>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <optional>
#include <unordered_map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lazuli {
using BigInt=firestone::bignum::BigInt;
class Error : public std::runtime_error {
public:
    std::string ruby_class;
    explicit Error(std::string message,std::string kind="RuntimeError")
        :std::runtime_error(std::move(message)),ruby_class(std::move(kind)){}
};
struct Object;
class Value {
public:
    using Array=std::vector<Value>;
    using Hash=std::vector<std::pair<Value,Value>>;
    using Ptr=std::shared_ptr<Object>;
    using Storage=std::variant<std::monostate,bool,std::int64_t,BigInt,double,Ptr>;
private:
    Storage data_;
public:
    Value()=default;
    Value(std::nullptr_t){}
    explicit Value(bool v):data_(v){}
    explicit Value(int v):data_(static_cast<std::int64_t>(v)){}
    explicit Value(std::int64_t v):data_(v){}
    explicit Value(double v):data_(v){}
    explicit Value(Ptr v):data_(std::move(v)){}
    explicit Value(std::string v):Value(string(std::move(v))){}
    explicit Value(const char* v):Value(string(v?v:"")){}
    static Value integer(std::int64_t v){return Value(v);}
    static Value integer(BigInt v){
        try{return Value(v.to_int64());}catch(const std::overflow_error&){Value out;out.data_=std::move(v);return out;}
    }
    static Value floating(double v){return Value(v);}
    static Value boolean(bool v){return Value(v);}
    static Value string(std::string v);
    static Value symbol(std::string v);
    static Value array(Array v={});
    static Value hash(Hash v={});
    static Value range(Value first,Value last,bool exclusive=false);
    static Value class_ref(std::string name,bool module=false);
    static Value instance(std::string name);
    static Value proc(std::shared_ptr<void> payload,bool lambda=false);
    static Value exception(std::string kind,std::string message);
    static Value regex(std::string pattern,std::string flags={});
    bool is_nil() const noexcept {return std::holds_alternative<std::monostate>(data_);}
    bool is_bool() const noexcept {return std::holds_alternative<bool>(data_);}
    bool is_small_int() const noexcept{return std::holds_alternative<std::int64_t>(data_);}
    bool is_bigint() const noexcept{return std::holds_alternative<BigInt>(data_);}
    bool is_int() const noexcept {return is_small_int()||is_bigint();}
    bool is_float() const noexcept {return std::holds_alternative<double>(data_);}
    bool is_object() const noexcept {return std::holds_alternative<Ptr>(data_)&&bool(std::get<Ptr>(data_));}
    bool is_string() const noexcept;
    bool is_symbol() const noexcept;
    bool is_array() const noexcept;
    bool is_hash() const noexcept;
    bool is_range() const noexcept;
    bool is_proc() const noexcept;
    bool is_class() const noexcept;
    bool is_rational() const noexcept;
    bool is_complex() const noexcept;
    bool truthy() const noexcept {return !is_nil()&&(!is_bool()||std::get<bool>(data_));}
    explicit operator bool() const noexcept {return truthy();}
    bool as_bool() const {if(!is_bool())throw Error("expected Boolean","TypeError");return std::get<bool>(data_);}
    std::int64_t as_int() const {
        if(is_small_int())return std::get<std::int64_t>(data_);
        if(is_bigint())try{return std::get<BigInt>(data_).to_int64();}catch(const std::overflow_error&){throw Error("integer does not fit int64","RangeError");}
        throw Error("expected Integer","TypeError");
    }
    BigInt as_bigint() const {if(is_small_int())return BigInt(as_int());if(is_bigint())return std::get<BigInt>(data_);throw Error("expected Integer","TypeError");}
    double as_double() const;
    Ptr ptr() const {if(!is_object())throw Error("expected heap object","TypeError");return std::get<Ptr>(data_);}
    const Storage& storage()const noexcept{return data_;}
    const std::string& as_string() const;
    std::string& mutable_string() const;
    Array& array_items() const;
    Hash& hash_items() const;
    // Mutable Ruby object contents are shared, even when a handle is const.
    bool frozen() const noexcept;
    void freeze() const;
    std::string class_name() const;
    std::string dispatch_class() const;
    std::string inspect() const;
    std::string to_s() const;
    bool equal(const Value& other) const;
    bool eql(const Value& other) const;
};
enum class ObjectKind { String, Symbol, Array, Hash, Range, Class, Module, Instance, Proc, Exception, Regex, Rational, Complex };
struct Object {
    ObjectKind kind{ObjectKind::Instance};
    std::string name; // instance class; represented class/module; exception class
    std::string text; // string/symbol/exception message/regexp pattern
    std::string flags;
    Value::Array items;
    Value::Hash entries;
    Value first, last;
    bool exclusive{}, lambda{}, frozen{};
    std::map<std::string,Value,std::less<>> ivars;
    std::shared_ptr<void> payload;
};
// Per-interpreter allocation accounting and conservative cycle collection.
// Values held by application code, VM frames or opaque native payloads are
// roots by reference count. Traverse only the visible Ruby object edges;
// opaque native payload ownership is deliberately conservative.
class Heap {
    std::vector<std::weak_ptr<Object>> objects_;
    std::size_t limit_;
    template<class F> static void edges(const Object& o,F visit) {
        for(auto& v:o.items)visit(v);
        for(auto& [k,v]:o.entries){visit(k);visit(v);}
        for(auto& [name,v]:o.ivars)visit(v);
        visit(o.first);visit(o.last);
    }
public:
    explicit Heap(std::size_t limit=100000):limit_(limit){}
    Heap(const Heap&)=delete;Heap& operator=(const Heap&)=delete;
    ~Heap(){try{collect();}catch(...){}}
    std::size_t tracked() const noexcept {return objects_.size();}
    std::size_t collect() {
        std::vector<std::shared_ptr<Object>> nodes;
        nodes.reserve(objects_.size());
        std::unordered_map<const Object*,std::size_t> index;
        for(auto& weak:objects_)if(auto o=weak.lock()){
            if(index.emplace(o.get(),nodes.size()).second)nodes.push_back(std::move(o));
        }
        auto target=[&](const Value& v)->std::optional<std::size_t>{
            if(!v.is_object())return {};
            auto it=index.find(std::get<Value::Ptr>(v.storage()).get());
            if(it==index.end())return {};
            return it->second;
        };
        std::vector<std::size_t> incoming(nodes.size(),0);
        for(auto& node:nodes)edges(*node,[&](const Value& v){if(auto i=target(v))++incoming[*i];});
        std::vector<unsigned char> live(nodes.size(),0);
        std::vector<std::size_t> todo;
        for(std::size_t i=0;i<nodes.size();++i)
            if(static_cast<std::size_t>(nodes[i].use_count())>incoming[i]+1){live[i]=1;todo.push_back(i);}
        for(std::size_t at=0;at<todo.size();++at)
            edges(*nodes[todo[at]],[&](const Value& v){if(auto j=target(v);j&&!live[*j]){live[*j]=1;todo.push_back(*j);}});
        std::size_t collected=0;
        for(std::size_t i=0;i<nodes.size();++i) if(!live[i]){
            auto& o=*nodes[i];o.items.clear();o.entries.clear();o.ivars.clear();o.first={};o.last={};++collected;
        }
        nodes.clear();
        std::erase_if(objects_,[](auto& p){return p.expired();});
        return collected;
    }
    void track(const std::shared_ptr<Object>& o) {
        if(objects_.size()>=limit_){
            collect();
            if(objects_.size()>=limit_)throw Error("heap object limit exceeded","NoMemoryError");
        }
        objects_.push_back(o);
    }
};
inline thread_local Heap* active_heap=nullptr;
class HeapScope {
    Heap* saved_;
public:
    explicit HeapScope(Heap& heap)noexcept:saved_(active_heap){active_heap=&heap;}
    ~HeapScope(){active_heap=saved_;}
    HeapScope(const HeapScope&)=delete;HeapScope& operator=(const HeapScope&)=delete;
};
inline Value make_object(ObjectKind k,std::string name={},std::string text={}) {
    auto o=std::make_shared<Object>();o->kind=k;o->name=std::move(name);o->text=std::move(text);if(active_heap)active_heap->track(o);return Value(o);
}
inline Value Value::string(std::string v){return make_object(ObjectKind::String,"String",std::move(v));}
inline Value Value::symbol(std::string v){auto o=make_object(ObjectKind::Symbol,"Symbol",std::move(v));o.ptr()->frozen=true;return o;}
inline Value Value::array(Array v){auto o=make_object(ObjectKind::Array,"Array");o.ptr()->items=std::move(v);return o;}
inline Value Value::hash(Hash v){auto o=make_object(ObjectKind::Hash,"Hash");o.ptr()->entries=std::move(v);return o;}
inline Value Value::range(Value a,Value b,bool e){auto o=make_object(ObjectKind::Range,"Range");o.ptr()->first=std::move(a);o.ptr()->last=std::move(b);o.ptr()->exclusive=e;return o;}
inline Value Value::class_ref(std::string n,bool m){return make_object(m?ObjectKind::Module:ObjectKind::Class,std::move(n));}
inline Value Value::instance(std::string n){return make_object(ObjectKind::Instance,std::move(n));}
inline Value Value::proc(std::shared_ptr<void> p,bool l){auto o=make_object(ObjectKind::Proc,"Proc");o.ptr()->payload=std::move(p);o.ptr()->lambda=l;return o;}
inline Value Value::exception(std::string n,std::string m){return make_object(ObjectKind::Exception,std::move(n),std::move(m));}
inline Value Value::regex(std::string p,std::string f){auto o=make_object(ObjectKind::Regex,"Regexp",std::move(p));o.ptr()->flags=std::move(f);return o;}
inline bool Value::is_string()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::String;}
inline bool Value::is_symbol()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Symbol;}
inline bool Value::is_array()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Array;}
inline bool Value::is_hash()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Hash;}
inline bool Value::is_range()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Range;}
inline bool Value::is_proc()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Proc;}
inline bool Value::is_class()const noexcept{return is_object()&&(std::get<Ptr>(data_)->kind==ObjectKind::Class||std::get<Ptr>(data_)->kind==ObjectKind::Module);}
inline bool Value::is_rational()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Rational;}
inline bool Value::is_complex()const noexcept{return is_object()&&std::get<Ptr>(data_)->kind==ObjectKind::Complex;}
inline double Value::as_double()const{
    if(is_float())return std::get<double>(data_);
    if(is_small_int())return static_cast<double>(as_int());
    if(is_bigint())return std::strtod(std::get<BigInt>(data_).to_string().c_str(),nullptr);
    if(is_rational()){
        auto n=ptr()->first.as_bigint(),d=ptr()->last.as_bigint();
        if(n.is_zero())return 0.0;
        // Scale both exactly before conversion so enormous normalized ratios
        // do not produce inf/inf. Preserve sign, underflow and overflow.
        auto nb=n.bit_length(),db=d.bit_length();
        auto ns=nb>54?nb-54:0,ds=db>54?db-54:0;
        auto a=std::strtod((n.abs()>>ns).to_string().c_str(),nullptr);
        auto b=std::strtod((d>>ds).to_string().c_str(),nullptr);
        auto delta=static_cast<long long>(ns)-static_cast<long long>(ds);
        double value=delta>2000?std::numeric_limits<double>::infinity():delta<-2000?0.0:std::ldexp(a/b,static_cast<int>(delta));
        return n.negative()?-value:value;
    }
    throw Error("expected real Numeric","TypeError");
}
inline const std::string& Value::as_string()const {if(!is_string()&&!is_symbol())throw Error("expected String or Symbol","TypeError");return ptr()->text;}
inline std::string& Value::mutable_string()const {if(!is_string())throw Error("expected String","TypeError");if(frozen())throw Error("can't modify frozen String","FrozenError");return ptr()->text;}
inline Value::Array& Value::array_items()const {if(!is_array())throw Error("expected Array","TypeError");return ptr()->items;}
inline Value::Hash& Value::hash_items()const {if(!is_hash())throw Error("expected Hash","TypeError");return ptr()->entries;}
inline bool Value::frozen()const noexcept{return !is_object()||std::get<Ptr>(data_)->frozen;}
inline void Value::freeze()const {if(is_object())ptr()->frozen=true;}
inline std::string Value::class_name()const {
    if(is_nil())return "NilClass";
    if(is_bool())return truthy()?"TrueClass":"FalseClass";
    if(is_int())return "Integer";
    if(is_float())return "Float";
    auto o=ptr();if(o->kind==ObjectKind::Class)return "Class";if(o->kind==ObjectKind::Module)return "Module";return o->name;
}
inline std::string Value::dispatch_class()const {return is_class()?ptr()->name:class_name();}
namespace value_detail {
inline std::string quote(std::string_view s){
    std::string out="\"";
    const char* hex="0123456789ABCDEF";
    auto escaped_byte=[&](unsigned c){out+="\\x";out+=hex[c>>4];out+=hex[c&15];};
    auto escaped_unicode=[&](unsigned c){out+="\\u";for(int n=12;n>=0;n-=4)out+=hex[(c>>n)&15];};
    for(std::size_t i=0;i<s.size();){
        auto c=static_cast<unsigned char>(s[i++]);
        switch(c){
            case '"':out+="\\\"";continue;case '\\':out+="\\\\";continue;
            case '\a':out+="\\a";continue;case '\b':out+="\\b";continue;case '\t':out+="\\t";continue;
            case '\n':out+="\\n";continue;case '\v':out+="\\v";continue;case '\f':out+="\\f";continue;
            case '\r':out+="\\r";continue;case 27:out+="\\e";continue;
            case '#':if(i<s.size()&&(s[i]=='{'||s[i]=='$'||s[i]=='@'))out+='\\';out+='#';continue;
            default:break;
        }
        if(c<32||c==127){escaped_unicode(c);continue;}
        if(c<128){out+=static_cast<char>(c);continue;}
        std::size_t len=c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
        unsigned cp=len==2?c&31:len==3?c&15:c&7;
        bool valid=len&&len-1<=s.size()-i;
        for(std::size_t k=0;valid&&k<len-1;++k){auto b=static_cast<unsigned char>(s[i+k]);if((b&0xc0)!=0x80)valid=false;else cp=(cp<<6)|(b&63);}
        valid=valid&&(len==2||cp>= (len==3?0x800u:0x10000u))&&cp<=0x10ffff&&!(cp>=0xd800&&cp<=0xdfff);
        if(!valid){escaped_byte(c);continue;}
        if((cp>=0x80&&cp<=0x9f)||cp==0x2028||cp==0x2029)escaped_unicode(cp);
        else out.append(s.substr(i-1,len));
        i+=len-1;
    }
    return out+'"';
}
inline std::string float_text(double n){
    if(std::isnan(n))return "NaN";
    if(std::isinf(n))return n<0?"-Infinity":"Infinity";
    char buf[128];auto r=std::to_chars(buf,buf+sizeof(buf),n,std::chars_format::general);
    if(r.ec!=std::errc{})throw Error("Float formatting failed");
    std::string s(buf,r.ptr);if(s.find_first_of(".eE")==s.npos)s+=".0";return s;
}
inline std::string render(const Value& v,std::set<const Object*>& stack,unsigned depth,bool inspect){
    if(depth>128)return "...";
    if(v.is_nil())return inspect?"nil":"";
    if(v.is_bool())return v.truthy()?"true":"false";
    if(v.is_int())return v.as_bigint().to_string();
    if(v.is_float())return float_text(v.as_double());
    auto o=v.ptr();
    if(o->kind==ObjectKind::String)return inspect?quote(o->text):o->text;
    if(o->kind==ObjectKind::Symbol){
        if(!inspect)return o->text;
        if(!o->text.empty()&&o->text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_?!=")==std::string::npos)return ":"+o->text;
        return ":"+quote(o->text);
    }
    if(o->kind==ObjectKind::Rational){
        auto out=o->first.as_bigint().to_string()+"/"+o->last.as_bigint().to_string();
        return inspect?"("+out+")":out;
    }
    if(o->kind==ObjectKind::Complex){
        auto re=render(o->first,stack,depth+1,false),im=render(o->last,stack,depth+1,false);
        auto sign=im.starts_with("-")?"":"+";
        auto out=re+sign+im+"i";
        return inspect?"("+out+")":out;
    }
    if(o->kind==ObjectKind::Class||o->kind==ObjectKind::Module)return o->name;
    if(o->kind==ObjectKind::Exception)return inspect?"#<"+o->name+": "+o->text+">":o->text;
    if(o->kind==ObjectKind::Regex)return "/"+o->text+"/"+o->flags;
    if(o->kind==ObjectKind::Proc)return o->lambda?"#<Proc:lambda>":"#<Proc>";
    if(o->kind==ObjectKind::Instance)return "#<"+o->name+">";
    if(!stack.insert(o.get()).second)return o->kind==ObjectKind::Hash?"{...}":"[...]";
    struct Pop{std::set<const Object*>& seen;const Object* p;~Pop(){seen.erase(p);}}pop{stack,o.get()};
    if(o->kind==ObjectKind::Range)return render(o->first,stack,depth+1,true)+(o->exclusive?"...":"..")+render(o->last,stack,depth+1,true);
    std::string out=o->kind==ObjectKind::Array?"[":"{";
    if(o->kind==ObjectKind::Array){
        for(std::size_t i=0;i<o->items.size();++i){if(i)out+=", ";out+=render(o->items[i],stack,depth+1,true);if(out.size()>4*1024*1024)throw Error("inspection size limit");}
        return out+"]";
    }
    for(std::size_t i=0;i<o->entries.size();++i){if(i)out+=", ";out+=render(o->entries[i].first,stack,depth+1,true)+"=>"+render(o->entries[i].second,stack,depth+1,true);if(out.size()>4*1024*1024)throw Error("inspection size limit");}
    return out+"}";
}
inline std::optional<std::pair<BigInt,BigInt>> ratio(const Value& v){
    if(v.is_int())return std::pair{v.as_bigint(),BigInt(1)};
    if(v.is_rational())return std::pair{v.ptr()->first.as_bigint(),v.ptr()->last.as_bigint()};
    if(v.is_float()){
        auto f=v.as_double();if(!std::isfinite(f))return {};
        int e=0;auto m=std::frexp(f,&e);auto n=BigInt(static_cast<std::int64_t>(std::ldexp(m,53)));
        if(e>=53)return std::pair{n<<static_cast<std::size_t>(e-53),BigInt(1)};
        return std::pair{n,BigInt(1)<<static_cast<std::size_t>(53-e)};
    }
    return {};
}
inline bool eq(const Value& a,const Value& b,std::set<std::pair<const Object*,const Object*>>& seen,bool strict,unsigned depth){
    if(depth>128)throw Error("equality nesting limit");
    if(a.is_complex()||b.is_complex()){
        if(strict&&!(a.is_complex()&&b.is_complex()))return false;
        const auto ar=a.is_complex()?a.ptr()->first:a,ai=a.is_complex()?a.ptr()->last:Value(0);
        const auto br=b.is_complex()?b.ptr()->first:b,bi=b.is_complex()?b.ptr()->last:Value(0);
        return eq(ar,br,seen,strict,depth+1)&&eq(ai,bi,seen,strict,depth+1);
    }
    if(a.is_rational()||b.is_rational()){
        if(strict&&!(a.is_rational()&&b.is_rational()))return false;
        auto x=ratio(a),y=ratio(b);return x&&y&&x->first*y->second==y->first*x->second;
    }
    if(a.is_nil()||b.is_nil())return a.is_nil()&&b.is_nil();
    if(a.is_bool()||b.is_bool())return a.is_bool()&&b.is_bool()&&a.truthy()==b.truthy();
    if(a.is_int()&&b.is_int())return a.as_bigint()==b.as_bigint();
    if((a.is_int()||a.is_float())&&(b.is_int()||b.is_float())){
        if(strict&&a.is_int()!=b.is_int())return false;
        if(a.is_float()&&b.is_float())return a.as_double()==b.as_double();
        const auto i=a.is_int()?a.as_bigint():b.as_bigint();const auto f=a.is_float()?a.as_double():b.as_double();
        if(!std::isfinite(f)||std::trunc(f)!=f)return false;
        int exponent=0;auto m=std::frexp(f,&exponent);
        auto mant=static_cast<std::int64_t>(std::ldexp(m,53));
        auto n=BigInt(mant);
        if(exponent>=53)n<<=static_cast<std::size_t>(exponent-53);else n>>=static_cast<std::size_t>(53-exponent);
        return n==i;
    }
    if(!a.is_object()||!b.is_object())return false;
    auto x=a.ptr(),y=b.ptr();if(x==y)return true;if(x->kind!=y->kind)return false;
    switch(x->kind){
        case ObjectKind::String:case ObjectKind::Symbol:return x->text==y->text;
        case ObjectKind::Class:case ObjectKind::Module:return x->name==y->name;
        case ObjectKind::Regex:return x->text==y->text&&x->flags==y->flags;
        case ObjectKind::Array:case ObjectKind::Hash:case ObjectKind::Range:break;
        default:return false;
    }
    if(!seen.insert({x.get(),y.get()}).second)return true;
    struct Pop{decltype(seen) s;std::pair<const Object*,const Object*> p;~Pop(){s.erase(p);}}pop{seen,{x.get(),y.get()}};
    if(x->kind==ObjectKind::Range)return x->exclusive==y->exclusive&&eq(x->first,y->first,seen,strict,depth+1)&&eq(x->last,y->last,seen,strict,depth+1);
    if(x->kind==ObjectKind::Array){if(x->items.size()!=y->items.size())return false;for(std::size_t i=0;i<x->items.size();++i)if(!eq(x->items[i],y->items[i],seen,strict,depth+1))return false;return true;}
    if(x->entries.size()!=y->entries.size())return false;
    for(auto& [key,v]:x->entries){
        bool got=false;for(auto& [k,w]:y->entries)if(eq(key,k,seen,true,depth+1)){if(!eq(v,w,seen,strict,depth+1))return false;got=true;break;}
        if(!got)return false;
    }
    return true;
}
}
inline std::string Value::inspect()const{std::set<const Object*> seen;return value_detail::render(*this,seen,0,true);}
inline std::string Value::to_s()const{std::set<const Object*> seen;return value_detail::render(*this,seen,0,false);}
inline bool Value::equal(const Value& other)const{std::set<std::pair<const Object*,const Object*>> seen;return value_detail::eq(*this,other,seen,false,0);}
inline bool Value::eql(const Value& other)const{std::set<std::pair<const Object*,const Object*>> seen;return value_detail::eq(*this,other,seen,true,0);}
inline Value parse_integer(std::string_view text,std::size_t max_bits=65536){
    if(text.empty())throw Error("empty integer literal","SyntaxError");
    bool neg=false;
    if(text.front()=='-'||text.front()=='+'){neg=text.front()=='-';text.remove_prefix(1);}
    unsigned base=10;
    if(text.size()>1&&text.front()=='0'){
        char prefix=text[1];
        if(prefix=='x'||prefix=='X'){base=16;text.remove_prefix(2);}
        else if(prefix=='b'||prefix=='B'){base=2;text.remove_prefix(2);}
        else if(prefix=='o'||prefix=='O'){base=8;text.remove_prefix(2);}
        else if(prefix=='d'||prefix=='D'){base=10;text.remove_prefix(2);}
        else base=8;
    }
    if(text.empty()||text.size()>max_bits*2)throw Error("integer literal size or syntax limit","SyntaxError");
    std::string digits;digits.reserve(text.size());bool previous=false;
    for(char c:text){
        if(c=='_'){if(!previous)throw Error("invalid integer underscore","SyntaxError");previous=false;continue;}
        unsigned d=c>='0'&&c<='9'?static_cast<unsigned>(c-'0'):c>='a'&&c<='z'?static_cast<unsigned>(c-'a'+10):c>='A'&&c<='Z'?static_cast<unsigned>(c-'A'+10):36;
        if(d>=base)throw Error("invalid integer digit","SyntaxError");
        digits+=c;previous=true;
    }
    if(!previous)throw Error("invalid integer underscore","SyntaxError");
    BigInt n(digits,base);if(n.bit_length()>max_bits)throw Error("integer bit limit exceeded","RangeError");
    return Value::integer(neg?-n:std::move(n));
}
inline Value hash_get(const Value& h,const Value& k){for(auto& [key,v]:h.hash_items())if(key.eql(k))return v;return {};}
inline void hash_set(const Value& h,Value k,Value v) {
    if(h.frozen())throw Error("can't modify frozen Hash","FrozenError");
    for(auto& [key,item]:h.hash_items())if(key.eql(k)){item=std::move(v);return;}
    if(k.is_string()){k=Value::string(k.as_string());k.freeze();}
    h.hash_items().emplace_back(std::move(k),std::move(v));
}
}
#endif
