#ifndef LAZULI_VALUE_HPP
#define LAZULI_VALUE_HPP
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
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
    using Storage=std::variant<std::monostate,bool,std::int64_t,double,Ptr>;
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
    bool is_int() const noexcept {return std::holds_alternative<std::int64_t>(data_);}
    bool is_float() const noexcept {return std::holds_alternative<double>(data_);}
    bool is_object() const noexcept {return std::holds_alternative<Ptr>(data_)&&bool(std::get<Ptr>(data_));}
    bool is_string() const noexcept;
    bool is_symbol() const noexcept;
    bool is_array() const noexcept;
    bool is_hash() const noexcept;
    bool is_range() const noexcept;
    bool is_proc() const noexcept;
    bool is_class() const noexcept;
    bool truthy() const noexcept {return !is_nil()&&(!is_bool()||std::get<bool>(data_));}
    explicit operator bool() const noexcept {return truthy();}
    bool as_bool() const {if(!is_bool())throw Error("expected Boolean","TypeError");return std::get<bool>(data_);}
    std::int64_t as_int() const {if(!is_int())throw Error("expected Integer","TypeError");return std::get<std::int64_t>(data_);}
    double as_double() const {if(is_float())return std::get<double>(data_);if(is_int())return static_cast<double>(as_int());throw Error("expected Numeric","TypeError");}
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
enum class ObjectKind { String, Symbol, Array, Hash, Range, Class, Module, Instance, Proc, Exception, Regex };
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
inline Value make_object(ObjectKind k,std::string name={},std::string text={}) {
    auto o=std::make_shared<Object>();o->kind=k;o->name=std::move(name);o->text=std::move(text);return Value(o);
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
inline const std::string& Value::as_string()const {if(!is_string()&&!is_symbol())throw Error("expected String or Symbol","TypeError");return ptr()->text;}
inline std::string& Value::mutable_string()const {if(!is_string())throw Error("expected String","TypeError");if(frozen())throw Error("can't modify frozen String","FrozenError");return ptr()->text;}
inline Value::Array& Value::array_items()const {if(!is_array())throw Error("expected Array","TypeError");return ptr()->items;}
inline Value::Hash& Value::hash_items()const {if(!is_hash())throw Error("expected Hash","TypeError");return ptr()->entries;}
inline bool Value::frozen()const noexcept{return !is_object()||std::get<Ptr>(data_)->frozen;}
inline void Value::freeze()const {if(is_object())ptr()->frozen=true;}
inline std::string Value::class_name()const {
    if(is_nil())return "NilClass";if(is_bool())return truthy()?"TrueClass":"FalseClass";
    if(is_int())return "Integer";if(is_float())return "Float";
    auto o=ptr();if(o->kind==ObjectKind::Class)return "Class";if(o->kind==ObjectKind::Module)return "Module";return o->name;
}
inline std::string Value::dispatch_class()const {return is_class()?ptr()->name:class_name();}
namespace value_detail {
inline std::string quote(std::string_view s){
    std::string out="\"";
    const char* hex="0123456789ABCDEF";
    for(unsigned char c:s){
        switch(c){case '"':out+="\\\"";break;case '\\':out+="\\\\";break;case '\n':out+="\\n";break;
        case '\r':out+="\\r";break;case '\t':out+="\\t";break;default:
        if(c<32||c==127){out+="\\x";out+=hex[c>>4];out+=hex[c&15];}else out+=static_cast<char>(c);}
    }
    return out+'"';
}
inline std::string float_text(double n){
    if(std::isnan(n))return "NaN";if(std::isinf(n))return n<0?"-Infinity":"Infinity";
    char buf[128];auto r=std::to_chars(buf,buf+sizeof(buf),n,std::chars_format::general);
    if(r.ec!=std::errc{})throw Error("Float formatting failed");
    std::string s(buf,r.ptr);if(s.find_first_of(".eE")==s.npos)s+=".0";return s;
}
inline std::string render(const Value& v,std::set<const Object*>& stack,unsigned depth,bool inspect){
    if(depth>128)return "...";
    if(v.is_nil())return inspect?"nil":"";
    if(v.is_bool())return v.truthy()?"true":"false";
    if(v.is_int())return std::to_string(v.as_int());if(v.is_float())return float_text(v.as_double());
    auto o=v.ptr();
    if(o->kind==ObjectKind::String)return inspect?quote(o->text):o->text;
    if(o->kind==ObjectKind::Symbol){
        if(!inspect)return o->text;
        if(!o->text.empty()&&o->text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_?!=")==std::string::npos)return ":"+o->text;
        return ":"+quote(o->text);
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
inline bool eq(const Value& a,const Value& b,std::set<std::pair<const Object*,const Object*>>& seen,bool strict,unsigned depth){
    if(depth>128)throw Error("equality nesting limit");
    if(a.is_nil()||b.is_nil())return a.is_nil()&&b.is_nil();
    if(a.is_bool()||b.is_bool())return a.is_bool()&&b.is_bool()&&a.truthy()==b.truthy();
    if(a.is_int()&&b.is_int())return a.as_int()==b.as_int();
    if((a.is_int()||a.is_float())&&(b.is_int()||b.is_float())){
        if(strict&&a.is_int()!=b.is_int())return false;
        if(a.is_float()&&b.is_float())return a.as_double()==b.as_double();
        const auto i=a.is_int()?a.as_int():b.as_int();const auto f=a.is_float()?a.as_double():b.as_double();
        return std::isfinite(f)&&f>=-9223372036854775808.0&&f<9223372036854775808.0&&std::trunc(f)==f&&static_cast<std::int64_t>(f)==i;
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
inline Value hash_get(const Value& h,const Value& k){for(auto& [key,v]:h.hash_items())if(key.eql(k))return v;return {};}
inline void hash_set(const Value& h,Value k,Value v) {
    if(h.frozen())throw Error("can't modify frozen Hash","FrozenError");
    for(auto& [key,item]:h.hash_items())if(key.eql(k)){item=std::move(v);return;}
    if(k.is_string()){k=Value::string(k.as_string());k.freeze();}
    h.hash_items().emplace_back(std::move(k),std::move(v));
}
}
#endif
