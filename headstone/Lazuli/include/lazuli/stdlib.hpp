#ifndef LAZULI_STDLIB_HPP
#define LAZULI_STDLIB_HPP
#include "runtime.hpp"
#include "stdlib_text.hpp"
#include "stdlib_digest.hpp"
#include "stdlib_json.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numbers>
#include <numeric>
#include <tuple>

namespace lazuli {
namespace stdlib_detail {
using Args=std::vector<Value>;
inline constexpr auto any_arity=std::numeric_limits<std::size_t>::max();
inline void register_method(Registry& r,std::string cls,std::string name,std::size_t min,std::size_t max,NativeFunction impl) {
    if(r.find_method(cls,name))return; // permit aliases and preinstalled core implementations.
    r.method(std::move(cls),std::move(name),[min,max,impl=std::move(impl)](NativeContext& c,const Value& s,const Args& a,const Value& b){
        arity(a,min,max); c.tick();
        try{return impl(c,s,a,b);}catch(const std::invalid_argument& e){throw Error(e.what(),"ArgumentError");}
        catch(const std::length_error& e){throw Error(e.what(),"RangeError");}
        catch(const std::out_of_range& e){throw Error(e.what(),"RangeError");}
        catch(const std::filesystem::filesystem_error& e){throw Error(e.what(),"SystemCallError");}
    });
}
inline void register_class_method(Registry& r,std::string cls,std::string name,std::size_t min,std::size_t max,NativeFunction impl) {
    register_method(r,"Class:"+cls,std::move(name),min,max,std::move(impl));
}
inline void register_both(Registry& r,std::string cls,std::string name,std::size_t min,std::size_t max,NativeFunction impl) {
    register_class_method(r,cls,name,min,max,impl);
    register_method(r,std::move(cls),std::move(name),min,max,std::move(impl));
}
inline void klass(Registry& r,std::string name,bool module=false) {
    if(!r.find_constant(name))r.constant(name,Value::class_ref(name,module));
}
inline void constant(Registry& r,std::string name,Value v){if(!r.find_constant(name))r.constant(std::move(name),std::move(v));}
inline Value strings(std::vector<std::string> xs) {
    Args out;out.reserve(xs.size());for(auto& x:xs)out.push_back(Value::string(std::move(x)));return Value::array(std::move(out));
}
inline const std::string& str(const Value& v) {
    if(!v.is_string())throw Error("expected String","TypeError");
    return v.as_string();
}
inline std::string symbol_name(const Value& v){if(!v.is_string()&&!v.is_symbol())throw Error("expected String or Symbol","TypeError");return v.as_string();}
inline std::size_t size_arg(const Value& v,std::size_t max=text_limit) {
    auto x=v.as_int();if(x<0||std::uint64_t(x)>max)throw Error("size outside supported range","ArgumentError");return static_cast<std::size_t>(x);
}
inline Value count(std::size_t x){return Value(static_cast<std::int64_t>(x));}
inline void collection_limit(const NativeContext& c,std::size_t n){if(n>c.limits().max_collection)throw Error("collection limit exceeded","RangeError");}
inline Value option(const Value& h,std::string_view key) {
    if(!h.is_hash())throw Error("expected options Hash","TypeError");
    auto v=hash_get(h,Value::symbol(std::string(key)));
    return v.is_nil()?hash_get(h,Value::string(std::string(key))):v;
}
inline void check_options(const Value& h,std::initializer_list<std::string_view> names) {
    if(!h.is_hash())throw Error("expected options Hash","TypeError");
    for(auto const& [k,v]:h.hash_items()){
        auto key=symbol_name(k);
        if(std::find(names.begin(),names.end(),key)==names.end())throw Error("unsupported option: "+key,"ArgumentError");
    }
}
inline void mutate(const Value& self) {if(self.frozen())throw Error("can't modify frozen "+self.class_name(),"FrozenError");}
inline Value field(const Value& self,std::string_view key) {
    auto ptr=self.ptr();auto it=ptr->ivars.find(key);return it==ptr->ivars.end()?Value{}:it->second;
}
inline void field_set(const Value& self,std::string key,Value v){mutate(self);self.ptr()->ivars[std::move(key)]=std::move(v);}
inline void expect_block(const Value& b){if(b.is_nil())throw Error("no block given","LocalJumpError");}
inline void load_base64(Registry& r){
    klass(r,"Base64",true);
    register_method(r,"Base64","strict_encode64",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(b64_encode(str(a[0])));});
    register_method(r,"Base64","encode64",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(b64_encode(str(a[0]),false,true,true));});
    register_method(r,"Base64","strict_decode64",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(b64_decode(str(a[0]),true));});
    register_method(r,"Base64","decode64",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(b64_decode(str(a[0])));});
    register_method(r,"Base64","urlsafe_encode64",1,2,[](auto&,auto const&,auto const& a,auto const&){
        bool pad=true;if(a.size()==2){check_options(a[1],{"padding"});auto p=option(a[1],"padding");if(!p.is_nil())pad=p.truthy();}
        return Value::string(b64_encode(str(a[0]),true,pad));});
    register_method(r,"Base64","urlsafe_decode64",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(b64_decode(str(a[0]),true,true));});
}
inline void load_json(Registry& r){
    klass(r,"JSON",true);klass(r,"JSON::ParserError");klass(r,"JSON::NestingError");klass(r,"JSON::GeneratorError");
    register_method(r,"JSON","parse",1,2,[](auto& c,auto const&,auto const& a,auto const&){
        bool symbols=false;std::size_t depth=100;
        if(a.size()==2){check_options(a[1],{"symbolize_names","max_nesting"});symbols=option(a[1],"symbolize_names").truthy();
            auto d=option(a[1],"max_nesting");if(d.is_bool()&&!d.truthy())depth=c.limits().max_depth;else if(!d.is_nil())depth=size_arg(d,c.limits().max_depth);}
        return JsonReader(c,str(a[0]),symbols,depth).read();});
    register_method(r,"JSON","load",1,1,[](auto& c,auto const&,auto const& a,auto const&){return JsonReader(c,str(a[0])).read();});
    for(auto name:{"generate","dump","fast_generate","pretty_generate"}){
        auto pretty=std::string_view(name)=="pretty_generate";
        register_method(r,"JSON",name,1,1,[pretty](auto& c,auto const&,auto const& a,auto const&){return Value::string(json_generate(c,a[0],pretty));});
    }
}
inline char csv_separator(const Args& a,std::size_t index) {
    if(a.size()<=index)return ',';
    check_options(a[index],{"col_sep"});
    auto opt=option(a[index],"col_sep");
    if(opt.is_nil())return ',';
    auto s=str(opt);if(s.size()!=1||s[0]=='"'||s[0]=='\n'||s[0]=='\r')throw Error("CSV col_sep must be one byte","ArgumentError");
    return s[0];
}
inline Value csv_row(CsvRow row){
    Args values;values.reserve(row.size());for(auto& x:row)values.push_back(x?Value::string(std::move(*x)):Value{});return Value::array(std::move(values));
}
inline CsvRow csv_values(const Value& v){
    CsvRow row;for(auto const& x:v.array_items()){if(x.is_nil())row.push_back(std::nullopt);else row.push_back(x.to_s());}return row;
}
inline void load_csv(Registry& r){
    klass(r,"CSV");klass(r,"CSV::MalformedCSVError");
    auto parse=[](NativeContext& c,const Args& a){
        auto separator=csv_separator(a,1);
        try{auto rows=csv_parse(str(a[0]),separator);collection_limit(c,rows.size());Args output;
            for(auto& row:rows){c.tick();collection_limit(c,row.size());output.push_back(csv_row(std::move(row)));}return Value::array(std::move(output));}
        catch(const std::invalid_argument& e){throw Error(e.what(),"CSV::MalformedCSVError");}
    };
    register_class_method(r,"CSV","parse",1,2,[parse](auto& c,auto const&,auto const& a,auto const& b){auto v=parse(c,a);
        if(b.is_nil())return v;
        for(auto const& row:v.array_items())c.yield(b,{row});
        return Value{};});
    register_class_method(r,"CSV","parse_line",1,2,[parse](auto& c,auto const&,auto const& a,auto const&){auto v=parse(c,a);return v.array_items().empty()?Value{}:v.array_items().front();});
    register_class_method(r,"CSV","generate_line",1,2,[](auto&,auto const&,auto const& a,auto const&){return Value::string(csv_emit(csv_values(a[0]),csv_separator(a,1)));});
}
inline void load_digest(Registry& r){
    klass(r,"Digest",true);
    for(auto name:{"MD5","SHA1","SHA256","SHA384","SHA512"}){
        std::string algorithm=name,cls="Digest::"+algorithm;
        klass(r,cls);
        register_class_method(r,cls,"new",0,0,[cls](auto&,auto const&,auto const&,auto const&){auto v=Value::instance(cls);v.ptr()->text.clear();return v;});
        for(auto mode:{"digest","hexdigest","base64digest","digest!","hexdigest!","base64digest!"}){
            std::string operation=mode;
            register_both(r,cls,operation,0,1,[algorithm,operation](auto&,auto const& self,auto const& a,auto const&){
                bool instance=!self.is_class();if(!instance&&a.empty())throw Error("wrong number of arguments","ArgumentError");
                if(!instance&&operation.back()=='!')throw Error("undefined class digest mutation","NoMethodError");
                std::string data=a.empty()?self.ptr()->text:str(a[0]);
                auto result=digest(algorithm,data);
                if(instance&&(operation.back()=='!'||!a.empty())){mutate(self);self.ptr()->text.clear();}
                if(operation.starts_with("hex"))result=hex_encode(result);
                else if(operation.starts_with("base64"))result=b64_encode(result);
                return Value::string(std::move(result));
            });
        }
        for(auto name2:{"update","<<"})register_method(r,cls,name2,1,1,[](auto&,auto const& self,auto const& a,auto const&){
            if(self.is_class())throw Error("digest instance expected","TypeError");
            mutate(self);
            auto& buf=self.ptr()->text;
            auto const& s=str(a[0]);
            if(buf.size()>text_limit||s.size()>text_limit-buf.size())throw Error("digest input limit","RangeError");
            buf+=s;
            return self;});
        register_method(r,cls,"reset",0,0,[](auto&,auto const& self,auto const&,auto const&){mutate(self);self.ptr()->text.clear();return self;});
        register_method(r,cls,"digest_length",0,0,[algorithm](auto&,auto const&,auto const&,auto const&){return count(digest(algorithm,"").size());});
        register_method(r,cls,"block_length",0,0,[algorithm](auto&,auto const&,auto const&,auto const&){return Value(algorithm=="SHA384"||algorithm=="SHA512"?128:64);});
        register_method(r,cls,"to_s",0,0,[algorithm](auto&,auto const& self,auto const&,auto const&){return self.is_class()?Value::string(self.to_s()):Value::string(hex_encode(digest(algorithm,self.ptr()->text)));});
    }
}
inline void load_shellwords(Registry& r){
    klass(r,"Shellwords",true);
    for(auto alias:{"split","shellsplit"})register_method(r,"Shellwords",alias,1,1,[](auto&,auto const&,auto const& a,auto const&){return strings(shell_split(str(a[0])));});
    for(auto alias:{"escape","shellescape"})register_method(r,"Shellwords",alias,1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(shell_escape(a[0].to_s()));});
    for(auto alias:{"join","shelljoin"})register_method(r,"Shellwords",alias,1,1,[](auto&,auto const&,auto const& a,auto const&){
        std::string result;bool first=true;for(auto const& x:a[0].array_items()){if(!first)result+=' ';first=false;result+=shell_escape(x.to_s());check_size(result.size());}return Value::string(std::move(result));});
    register_method(r,"String","shellsplit",0,0,[](auto&,auto const& s,auto const&,auto const&){return strings(shell_split(str(s)));});
    register_method(r,"String","shellescape",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::string(shell_escape(str(s)));});
    register_method(r,"Array","shelljoin",0,0,[](auto& c,auto const& s,auto const&,auto const&){return c.invoke(c.constant("Shellwords"),"join",{s});});
}
inline void load_cgi(Registry& r){
    klass(r,"CGI");
    register_class_method(r,"CGI","escape",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_encode(str(a[0]),true));});
    register_class_method(r,"CGI","unescape",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_decode(str(a[0]),true,false));});
    register_class_method(r,"CGI","escapeURIComponent",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_encode(str(a[0]),false));});
    register_class_method(r,"CGI","unescapeURIComponent",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_decode(str(a[0]),false,false));});
    register_class_method(r,"CGI","escapeHTML",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(html_escape(str(a[0])));});
    register_class_method(r,"CGI","unescapeHTML",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(html_unescape(str(a[0])));});
}
inline void load_abbrev(Registry& r){
    klass(r,"Abbrev",true);
    auto abbrev=[](NativeContext& c,const Value& array,const Args& a){
        std::map<std::string,std::pair<std::string,unsigned>,std::less<>> prefixes;
        std::set<std::string,std::less<>> words;
        for(auto const& v:array.array_items()){
            auto const& word=str(v);if(!words.insert(word).second)continue;
            for(std::size_t i=1;i<=word.size();++i){c.tick();auto key=word.substr(0,i);auto& entry=prefixes[key];entry.first=word;++entry.second;collection_limit(c,prefixes.size());}
        }
        auto result=Value::hash();
        auto match=[&](std::string_view word){return a.empty()||word.starts_with(str(a[0]));};
        for(auto& [key,v]:prefixes)if(v.second==1&&match(key))hash_set(result,Value::string(key),Value::string(v.first));
        for(auto& word:words)if(match(word))hash_set(result,Value::string(word),Value::string(word));
        return result;
    };
    register_method(r,"Abbrev","abbrev",1,2,[abbrev](auto& c,auto const&,auto const& a,auto const&){return abbrev(c,a[0],Args(a.begin()+1,a.end()));});
    register_method(r,"Array","abbrev",0,1,[abbrev](auto& c,auto const& s,auto const& a,auto const&){return abbrev(c,s,a);});
}
inline bool set_contains(const Value& set,const Value& v){auto& xs=set.ptr()->items;return std::any_of(xs.begin(),xs.end(),[&](auto const& x){return x.eql(v);});}
inline void set_insert(NativeContext& c,const Value& set,Value v){mutate(set);if(set_contains(set,v))return;collection_limit(c,set.ptr()->items.size()+1);if(v.is_string()){v=Value::string(v.as_string());v.freeze();}set.ptr()->items.push_back(std::move(v));}
inline void load_set(Registry& r){
    klass(r,"Set");
    register_class_method(r,"Set","new",0,1,[](auto& c,auto const&,auto const& a,auto const& b){auto s=Value::instance("Set");
        if(!a.empty()&&!a[0].is_nil()){auto list=a[0].is_array()?a[0]:c.invoke(a[0],"to_a");for(auto const& v:list.array_items()){c.tick();set_insert(c,s,b.is_nil()?v:c.yield(b,{v}));}}return s;});
    for(auto name:{"add","<<"})register_method(r,"Set",name,1,1,[](auto& c,auto const& s,auto const& a,auto const&){set_insert(c,s,a[0]);return s;});
    register_method(r,"Set","add?",1,1,[](auto& c,auto const& s,auto const& a,auto const&){if(set_contains(s,a[0]))return Value{};set_insert(c,s,a[0]);return s;});
    register_method(r,"Set","delete",1,1,[](auto&,auto const& s,auto const& a,auto const&){mutate(s);auto& xs=s.ptr()->items;std::erase_if(xs,[&](auto const& x){return x.eql(a[0]);});return s;});
    register_method(r,"Set","delete?",1,1,[](auto& c,auto const& s,auto const& a,auto const&){if(!set_contains(s,a[0]))return Value{};return c.invoke(s,"delete",a);});
    register_method(r,"Set","clear",0,0,[](auto&,auto const& s,auto const&,auto const&){mutate(s);s.ptr()->items.clear();return s;});
    for(auto name:{"include?","member?","==="})register_method(r,"Set",name,1,1,[](auto&,auto const& s,auto const& a,auto const&){return Value(set_contains(s,a[0]));});
    for(auto name:{"size","length"})register_method(r,"Set",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return count(s.ptr()->items.size());});
    register_method(r,"Set","empty?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(s.ptr()->items.empty());});
    register_method(r,"Set","to_a",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::array(s.ptr()->items);});
    register_method(r,"Set","each",0,0,[](auto& c,auto const& s,auto const&,auto const& b){expect_block(b);auto xs=s.ptr()->items;for(auto& x:xs){c.tick();c.yield(b,{x});}return s;});
    for(auto name:{"union","|","+","intersection","&","difference","-"}) {
        std::string op=name;
        register_method(r,"Set",op,1,1,[op](auto& c,auto const& s,auto const& a,auto const&){
            auto other=a[0].class_name()=="Set"?a[0]:c.invoke(c.constant("Set"),"new",{a[0]});auto out=Value::instance("Set");
            bool unite=op=="union"||op=="|"||op=="+", intersect=op=="intersection"||op=="&";
            for(auto const& v:s.ptr()->items){c.tick();if(unite||(set_contains(other,v)==intersect))set_insert(c,out,v);}
            if(unite)for(auto const& v:other.ptr()->items){c.tick();
            set_insert(c,out,v);}return out;
        });
    }
    register_method(r,"Set","==",1,1,[](auto&,auto const& s,auto const& a,auto const&){
        if(a[0].class_name()!="Set"||s.ptr()->items.size()!=a[0].ptr()->items.size())return Value(false);
        for(auto const& v:s.ptr()->items)if(!set_contains(a[0],v))return Value(false);
        return Value(true);});
    register_method(r,"Set","subset?",1,1,[](auto&,auto const& s,auto const& a,auto const&){
        if(a[0].class_name()!="Set")throw Error("expected Set","ArgumentError");
        for(auto const& v:s.ptr()->items)if(!set_contains(a[0],v))return Value(false);
        return Value(true);});
    register_method(r,"Set","inspect",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::string("#<Set: {"+[&](){std::string result;for(auto const& x:s.ptr()->items){if(!result.empty())result+=", ";result+=x.inspect();}return result;}()+"}>");});
}
inline std::uint64_t mulmod(std::uint64_t a,std::uint64_t b,std::uint64_t m) {
    std::uint64_t result=0;a%=m;
    auto add=[m](std::uint64_t x,std::uint64_t y){return x>=m-y?x-(m-y):x+y;};
    while(b){if(b&1)result=add(result,a);b>>=1;if(b)a=add(a,a);}return result;
}
inline std::uint64_t powmod(std::uint64_t a,std::uint64_t b,std::uint64_t m) {
    std::uint64_t result=1;
    while(b){if(b&1)result=mulmod(result,a,m);b>>=1;if(b)a=mulmod(a,a,m);}return result;
}
inline bool prime(std::int64_t n) {
    if(n<2)return false;
    auto p=static_cast<std::uint64_t>(n);
    for(auto small:{2u,3u,5u,7u,11u,13u,17u,19u,23u,29u,31u,37u})if(p%small==0)return p==small;
    auto d=p-1;unsigned s=0;while((d&1)==0){d>>=1;++s;}
    // Deterministic Miller-Rabin bases for uint64.
    for(std::uint64_t a:{2ull,325ull,9375ull,28178ull,450775ull,9780504ull,1795265022ull}){
        if(a%p==0)continue;
        auto x=powmod(a%p,d,p);if(x==1||x==p-1)continue;
        bool passed=false;for(unsigned i=1;i<s;++i){x=mulmod(x,x,p);if(x==p-1){passed=true;break;}}
        if(!passed)return false;
    }
    return true;
}
inline Value prime_division(NativeContext& c,std::int64_t n) {
    if(n==0)throw Error("zero has no prime decomposition","ZeroDivisionError");
    Args result;std::uint64_t x;
    if(n<0){result.push_back(Value::array({Value(-1),Value(1)}));x=std::uint64_t(-(n+1))+1;}else x=std::uint64_t(n);
    for(std::uint64_t p=2;p<=x/p;p+=(p==2?1:2)){
        c.tick();if(x%p)continue;
        int e=0;do{x/=p;++e;}while(x%p==0);
        result.push_back(Value::array({Value(static_cast<std::int64_t>(p)),Value(e)}));
    }
    if(x>1)result.push_back(Value::array({Value(static_cast<std::int64_t>(x)),Value(1)}));
    return Value::array(std::move(result));
}
inline void load_prime(Registry& r){
    klass(r,"Prime");
    register_class_method(r,"Prime","prime?",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value(prime(a[0].as_int()));});
    register_method(r,"Integer","prime?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(prime(s.as_int()));});
    register_class_method(r,"Prime","prime_division",1,1,[](auto& c,auto const&,auto const& a,auto const&){return prime_division(c,a[0].as_int());});
    register_method(r,"Integer","prime_division",0,0,[](auto& c,auto const& s,auto const&,auto const&){return prime_division(c,s.as_int());});
    register_class_method(r,"Prime","each",1,1,[](auto& c,auto const&,auto const& a,auto const& b){expect_block(b);auto max=a[0].as_int();Value last;
        for(std::int64_t n=2;n<=max;){c.tick();if(prime(n))last=c.yield(b,{Value(n)});if(n==max)break;++n;}return last;});
    register_class_method(r,"Prime","first",1,1,[](auto& c,auto const&,auto const& a,auto const&){auto n=size_arg(a[0],c.limits().max_collection);Args out;
        for(std::int64_t i=2;out.size()<n;++i){c.tick();if(prime(i))out.push_back(Value(i));if(i==std::numeric_limits<std::int64_t>::max())throw Error("prime search exceeds integer range","RangeError");}
        return Value::array(std::move(out));});
}
inline void load_math(Registry& r){
    klass(r,"Math",true);
    constant(r,"Math::PI",Value(std::numbers::pi_v<double>));
    constant(r,"Math::E",Value(std::numbers::e_v<double>));
    using Fn=double(*)(double);
    const std::pair<const char*,Fn> unary[]={{"sin",std::sin},{"cos",std::cos},{"tan",std::tan},
        {"asin",std::asin},{"acos",std::acos},{"atan",std::atan},{"sinh",std::sinh},{"cosh",std::cosh},{"tanh",std::tanh},
        {"asinh",std::asinh},{"acosh",std::acosh},{"atanh",std::atanh},{"exp",std::exp},{"log10",std::log10},
        {"log2",std::log2},{"sqrt",std::sqrt},{"cbrt",std::cbrt},{"erf",std::erf},{"erfc",std::erfc},{"gamma",std::tgamma}};
    for(auto [name,fn]:unary)register_method(r,"Math",name,1,1,[fn](auto&,auto const&,auto const& a,auto const&){
        auto x=a[0].as_double();auto result=fn(x);if(std::isnan(result)&&!std::isnan(x))throw Error("Numerical argument is out of domain","Math::DomainError");return Value(result);});
    register_method(r,"Math","log",1,2,[](auto&,auto const&,auto const& a,auto const&){auto x=a[0].as_double();double n=std::log(x);
        if(a.size()==2)n/=std::log(a[1].as_double());
        if(std::isnan(n)&&!std::isnan(x))throw Error("Numerical argument is out of domain","Math::DomainError");
        return Value(n);});
    register_method(r,"Math","hypot",2,2,[](auto&,auto const&,auto const& a,auto const&){return Value(std::hypot(a[0].as_double(),a[1].as_double()));});
    register_method(r,"Math","atan2",2,2,[](auto&,auto const&,auto const& a,auto const&){return Value(std::atan2(a[0].as_double(),a[1].as_double()));});
    register_method(r,"Math","frexp",1,1,[](auto&,auto const&,auto const& a,auto const&){int n=0;auto m=std::frexp(a[0].as_double(),&n);return Value::array({Value(m),Value(n)});});
    register_method(r,"Math","ldexp",2,2,[](auto&,auto const&,auto const& a,auto const&){auto n=a[1].as_int();if(n<std::numeric_limits<int>::min()||n>std::numeric_limits<int>::max())throw Error("exponent out of range","RangeError");return Value(std::ldexp(a[0].as_double(),static_cast<int>(n)));});
}
inline std::string random_bytes(NativeContext& c,std::size_t n) {
    require_capability(c,Capability::Random);
#if defined(__unix__) || defined(__APPLE__)
    std::ifstream input("/dev/urandom",std::ios::binary);
    if(!input)throw Error("OS random source unavailable","NotImplementedError");
    std::string result(n,'\0');if(n&&!input.read(result.data(),static_cast<std::streamsize>(n)))throw Error("OS random source failed","IOError");
    return result;
#else
    (void)n;throw Error("OS random source unavailable on this target","NotImplementedError");
#endif
}
inline void load_securerandom(Registry& r){
    klass(r,"SecureRandom",true);
    for(auto name:{"random_bytes","bytes","hex","base64","urlsafe_base64"}){
        std::string op=name;
        register_method(r,"SecureRandom",op,0,1,[op](auto& c,auto const&,auto const& a,auto const&){
            auto n=a.empty()?16:size_arg(a[0],1024*1024);auto bytes=random_bytes(c,n);
            if(op=="hex")return Value::string(hex_encode(bytes));
            if(op=="base64"||op=="urlsafe_base64")return Value::string(b64_encode(bytes,op=="urlsafe_base64",op=="base64"));
            return Value::string(std::move(bytes));});
    }
    register_method(r,"SecureRandom","uuid",0,0,[](auto& c,auto const&,auto const&,auto const&){
        auto bytes=random_bytes(c,16);bytes[6]=char((static_cast<unsigned char>(bytes[6])&15)|64);bytes[8]=char((static_cast<unsigned char>(bytes[8])&63)|128);
        auto h=hex_encode(bytes);return Value::string(h.substr(0,8)+"-"+h.substr(8,4)+"-"+h.substr(12,4)+"-"+h.substr(16,4)+"-"+h.substr(20));});
}
inline Value io_buffer(const Value& s){auto v=field(s,"buffer");if(!v.is_string())throw Error("uninitialized StringIO","IOError");return v;}
inline std::size_t io_pos(const Value& s){return size_arg(field(s,"pos"));}
inline bool io_closed(const Value& s,const char* type){return field(s,type).truthy();}
inline void io_need(const Value& s,const char* type){if(io_closed(s,type))throw Error("not opened for requested access","IOError");}
inline Value io_read(NativeContext&,const Value& s,const Args& a) {
    io_need(s,"closed_read");auto buffer=io_buffer(s);auto const& data=buffer.as_string();auto pos=io_pos(s);
    bool all=a.empty()||a[0].is_nil();auto n=all?text_limit:size_arg(a[0]);
    if(pos>=data.size()&&n&&!all){if(a.size()==2)a[1].mutable_string().clear();return {};}
    auto part=pos>=data.size()?std::string{}:data.substr(pos,n);
    field_set(s,"pos",count(pos+part.size()));
    if(a.size()==2){a[1].mutable_string()=part;return a[1];}
    return Value::string(std::move(part));
}
inline Value io_write(const Value& s,std::string_view x){
    io_need(s,"closed_write");mutate(s);auto buffer=io_buffer(s);auto& buf=buffer.mutable_string();auto p=field(s,"append").truthy()?buf.size():io_pos(s);
    if(p>text_limit||x.size()>text_limit-p)throw Error("StringIO buffer limit","RangeError");
    // x may alias the existing buffer; take a copy before mutating.
    std::string source(x);if(buf.size()<p)buf.resize(p,'\0');buf.replace(p,std::min(source.size(),buf.size()-p),source);field_set(s,"pos",count(p+source.size()));return count(source.size());
}
inline Value io_gets(const Value& s,const Args& a){
    io_need(s,"closed_read");auto buffer=io_buffer(s);auto const& data=buffer.as_string();auto pos=io_pos(s);
    if(pos>=data.size())return {};
    std::string separator=a.empty()?"\n":a[0].is_nil()?"":str(a[0]);
    if(!a.empty()&&!a[0].is_nil()&&separator.empty())throw Error("paragraph mode not implemented","NotImplementedError");
    auto end=separator.empty()?data.npos:data.find(separator,pos);
    auto stop=end==data.npos?data.size():end+separator.size();
    field_set(s,"pos",count(stop));field_set(s,"lineno",Value(field(s,"lineno").as_int()+1));
    return Value::string(data.substr(pos,stop-pos));
}
inline void load_stringio(Registry& r){
    klass(r,"StringIO");
    constant(r,"IO::SEEK_SET",Value(0));constant(r,"IO::SEEK_CUR",Value(1));constant(r,"IO::SEEK_END",Value(2));
    auto make=[](NativeContext&,const Args& a){
        auto io=Value::instance("StringIO");Value buf=a.empty()?Value::string(""):a[0];str(buf);std::string mode=a.size()<2?(buf.frozen()?"r":"r+"):str(a[1]);
        if(mode!="r"&&mode!="r+"&&mode!="w"&&mode!="w+"&&mode!="a"&&mode!="a+")throw Error("unsupported StringIO mode","ArgumentError");
        bool rd=mode[0]=='r'||mode.ends_with('+'),wr=mode[0]!='r'||mode.ends_with('+');
        if(wr&&buf.frozen())throw Error("frozen StringIO backing buffer","FrozenError");
        if(mode[0]=='w')buf.mutable_string().clear();
        field_set(io,"buffer",buf);
        field_set(io,"pos",count(mode[0]=='a'?buf.as_string().size():0));
        field_set(io,"closed_read",Value(!rd));field_set(io,"closed_write",Value(!wr));field_set(io,"append",Value(mode[0]=='a'));field_set(io,"lineno",Value(0));return io;
    };
    register_class_method(r,"StringIO","new",0,2,[make](auto& c,auto const&,auto const& a,auto const&){return make(c,a);});
    register_class_method(r,"StringIO","open",0,2,[make](auto& c,auto const&,auto const& a,auto const& b){auto v=make(c,a);if(b.is_nil())return v;
        struct Close{Value v;~Close(){v.ptr()->ivars["closed_read"]=Value(true);v.ptr()->ivars["closed_write"]=Value(true);}}close{v};return c.yield(b,{v});});
    register_method(r,"StringIO","read",0,2,[](auto& c,auto const& s,auto const& a,auto const&){return io_read(c,s,a);});
    register_method(r,"StringIO","write",1,1,[](auto&,auto const& s,auto const& a,auto const&){return io_write(s,a[0].to_s());});
    register_method(r,"StringIO","<<",1,1,[](auto&,auto const& s,auto const& a,auto const&){io_write(s,a[0].to_s());return s;});
    register_method(r,"StringIO","print",0,any_arity,[](auto&,auto const& s,auto const& a,auto const&){for(auto const& v:a)io_write(s,v.to_s());return Value{};});
    register_method(r,"StringIO","puts",0,any_arity,[](auto&,auto const& s,auto const& a,auto const&){if(a.empty())io_write(s,"\n");for(auto const& v:a){auto x=v.to_s();if(!x.ends_with('\n'))x+='\n';io_write(s,x);}return Value{};});
    register_method(r,"StringIO","gets",0,1,[](auto&,auto const& s,auto const& a,auto const&){return io_gets(s,a);});
    register_method(r,"StringIO","readline",0,1,[](auto&,auto const& s,auto const& a,auto const&){auto v=io_gets(s,a);if(v.is_nil())throw Error("end of file reached","EOFError");return v;});
    register_method(r,"StringIO","readlines",0,1,[](auto& c,auto const& s,auto const& a,auto const&){Args out;while(true){c.tick();auto line=io_gets(s,a);if(line.is_nil())break;collection_limit(c,out.size()+1);out.push_back(line);}return Value::array(std::move(out));});
    for(auto name:{"each","each_line"})register_method(r,"StringIO",name,0,1,[](auto& c,auto const& s,auto const& a,auto const& b){expect_block(b);while(true){c.tick();auto line=io_gets(s,a);if(line.is_nil())break;c.yield(b,{line});}return s;});
    for(auto name:{"pos","tell"})register_method(r,"StringIO",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return field(s,"pos");});
    register_method(r,"StringIO","pos=",1,1,[](auto&,auto const& s,auto const& a,auto const&){auto n=size_arg(a[0]);field_set(s,"pos",count(n));return a[0];});
    register_method(r,"StringIO","seek",1,2,[](auto&,auto const& s,auto const& a,auto const&){auto offset=a[0].as_int(),whence=a.size()==2?a[1].as_int():0;
        std::int64_t base=0;if(whence==1)base=static_cast<std::int64_t>(io_pos(s));else if(whence==2)base=static_cast<std::int64_t>(io_buffer(s).as_string().size());else if(whence!=0)throw Error("invalid seek whence","Errno::EINVAL");
        if(offset< -base||offset>static_cast<std::int64_t>(text_limit)-base)throw Error("invalid StringIO seek","Errno::EINVAL");
        field_set(s,"pos",Value(base+offset));
        return Value(0);});
    register_method(r,"StringIO","rewind",0,0,[](auto&,auto const& s,auto const&,auto const&){field_set(s,"pos",Value(0));field_set(s,"lineno",Value(0));return Value(0);});
    for(auto name:{"length","size"})register_method(r,"StringIO",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return count(io_buffer(s).as_string().size());});
    register_method(r,"StringIO","lineno",0,0,[](auto&,auto const& s,auto const&,auto const&){return field(s,"lineno");});
    register_method(r,"StringIO","string",0,0,[](auto&,auto const& s,auto const&,auto const&){return io_buffer(s);});
    for(auto name:{"eof","eof?"})register_method(r,"StringIO",name,0,0,[](auto&,auto const& s,auto const&,auto const&){io_need(s,"closed_read");return Value(io_pos(s)>=io_buffer(s).as_string().size());});
    register_method(r,"StringIO","truncate",1,1,[](auto&,auto const& s,auto const& a,auto const&){io_need(s,"closed_write");auto n=size_arg(a[0]);io_buffer(s).mutable_string().resize(n,'\0');return Value(0);});
    register_method(r,"StringIO","close",0,0,[](auto&,auto const& s,auto const&,auto const&){field_set(s,"closed_read",Value(true));field_set(s,"closed_write",Value(true));return Value{};});
    register_method(r,"StringIO","closed?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(io_closed(s,"closed_read")&&io_closed(s,"closed_write"));});
    for(auto mode:{"read","write"}){std::string key="closed_"+std::string(mode);register_method(r,"StringIO","closed_"+std::string(mode)+"?",0,0,[key](auto&,auto const& s,auto const&,auto const&){return field(s,key);});
        register_method(r,"StringIO","close_"+std::string(mode),0,0,[key](auto&,auto const& s,auto const&,auto const&){field_set(s,key,Value(true));return Value{};});}
}inline std::string ascii_lower(std::string s){
    for(auto& c:s)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
    return s;
}
inline Value uri_parse(std::string text) {
    check_size(text.size());
    for(std::size_t i=0;i<text.size();++i){
        auto c=static_cast<unsigned char>(text[i]);if(c<=32||c>=127)throw Error("URI must be ASCII and contain no spaces","URI::InvalidURIError");
        if(c=='%'&&(i+2>=text.size()||hexvalue(text[i+1])<0||hexvalue(text[i+2])<0))throw Error("invalid URI percent escape","URI::InvalidURIError");
    }
    std::string_view rest=text;
    std::string scheme;auto colon=rest.find(':');auto slash=rest.find_first_of("/?#");
    if(colon!=rest.npos&&(slash==rest.npos||colon<slash)){
        auto s=rest.substr(0,colon);if(s.empty()||!ascii_alpha(s.front())||
            !std::all_of(s.begin()+1,s.end(),[](auto c){return ascii_alnum(c)||c=='+'||c=='.'||c=='-';}))
            throw Error("invalid URI scheme","URI::InvalidURIError");
        scheme=ascii_lower(std::string(s));rest.remove_prefix(colon+1);
    }
    std::string cls="URI::Generic";
    if(scheme=="http")cls="URI::HTTP";else if(scheme=="https")cls="URI::HTTPS";else if(scheme=="ftp")cls="URI::FTP";else if(scheme=="file")cls="URI::File";
    auto out=Value::instance(cls);out.ptr()->text=text;
    field_set(out,"scheme",scheme.empty()?Value{}:Value::string(scheme));
    std::optional<std::int64_t> port;
    if(rest.starts_with("//")){
        rest.remove_prefix(2);auto end=rest.find_first_of("/?#");auto authority=rest.substr(0,end);
        rest=end==rest.npos?std::string_view{}:rest.substr(end);
        auto at=authority.rfind('@');
        if(at!=authority.npos){field_set(out,"userinfo",Value::string(std::string(authority.substr(0,at))));authority.remove_prefix(at+1);}
        std::string_view host=authority,port_text;bool has_port=false;
        if(!authority.empty()&&authority.front()=='['){
            auto close=authority.find(']');if(close==authority.npos)throw Error("invalid bracketed URI host","URI::InvalidURIError");
            host=authority.substr(0,close+1);
            if(close+1<authority.size()){if(authority[close+1]!=':')throw Error("invalid URI authority","URI::InvalidURIError");port_text=authority.substr(close+2);has_port=true;}
        }else if(auto sep=authority.find(':');sep!=authority.npos){host=authority.substr(0,sep);port_text=authority.substr(sep+1);has_port=true;}
        if(has_port){
            std::int64_t n=0;if(!port_text.empty()){auto result=std::from_chars(port_text.data(),port_text.data()+port_text.size(),n);
                if(result.ec!=std::errc{}||result.ptr!=port_text.data()+port_text.size()||n<0||n>65535)throw Error("invalid URI port","URI::InvalidURIError");
                port=n;}
        }
        field_set(out,"host",host.empty()?Value{}:Value::string(std::string(host)));
    }
    if(!port&&(scheme=="http"||scheme=="https"||scheme=="ftp"))port=scheme=="http"?80:scheme=="https"?443:21;
    field_set(out,"port",port?Value(*port):Value{});
    auto frag=rest.find('#');if(frag!=rest.npos){field_set(out,"fragment",Value::string(std::string(rest.substr(frag+1))));rest=rest.substr(0,frag);}
    auto query=rest.find('?');if(query!=rest.npos){field_set(out,"query",Value::string(std::string(rest.substr(query+1))));rest=rest.substr(0,query);}
    field_set(out,"path",Value::string(std::string(rest)));return out;
}
inline void load_uri(Registry& r){
    klass(r,"URI",true);klass(r,"URI::InvalidURIError");
    register_method(r,"URI","parse",1,1,[](auto&,auto const&,auto const& a,auto const&){return uri_parse(str(a[0]));});
    register_method(r,"URI","encode_www_form_component",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_encode(a[0].to_s(),true));});
    register_method(r,"URI","decode_www_form_component",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_decode(str(a[0]),true));});
    register_method(r,"URI","encode_uri_component",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_encode(a[0].to_s(),false));});
    register_method(r,"URI","decode_uri_component",1,1,[](auto&,auto const&,auto const& a,auto const&){return Value::string(percent_decode(str(a[0]),false));});
    register_method(r,"URI","encode_www_form",1,1,[](auto& c,auto const&,auto const& a,auto const&){
        std::string out;bool first=true;
        auto emit=[&](auto const& key,auto const& v){c.tick();if(!first)out+='&';first=false;out+=percent_encode(key.to_s(),true);if(!v.is_nil()){out+='=';out+=percent_encode(v.to_s(),true);}check_size(out.size());};
        auto pair=[&](auto const& key,auto const& v){if(v.is_array())for(auto const& x:v.array_items())emit(key,x);else emit(key,v);};
        if(a[0].is_hash())for(auto const& [k,v]:a[0].hash_items())pair(k,v);
        else for(auto const& e:a[0].array_items()){if(!e.is_array()||e.array_items().empty()||e.array_items().size()>2)throw Error("expected URI field pair","ArgumentError");
            auto& list=e.array_items();pair(list[0],list.size()==2?list[1]:Value{});}return Value::string(std::move(out));});
    register_method(r,"URI","decode_www_form",1,1,[](auto& c,auto const&,auto const& a,auto const&){
        auto input=std::string_view(str(a[0]));Args out;
        while(!input.empty()){c.tick();auto end=input.find('&');auto part=input.substr(0,end);if(!part.empty()){
            auto eq=part.find('=');auto k=part.substr(0,eq),v=eq==part.npos?std::string_view{}:part.substr(eq+1);
            collection_limit(c,out.size()+1);out.push_back(Value::array({Value::string(percent_decode(k,true,true)),Value::string(percent_decode(v,true,true))}));}
            if(end==input.npos)break;
            input.remove_prefix(end+1);
        }return Value::array(std::move(out));});
    for(auto cls:{"URI::Generic","URI::HTTP","URI::HTTPS","URI::FTP","URI::File"}){
        klass(r,cls);
        for(auto name:{"scheme","userinfo","host","port","path","query","fragment"}){
            std::string field_name=name;register_method(r,cls,name,0,0,[field_name](auto&,auto const& s,auto const&,auto const&){return field(s,field_name);});}
        for(auto name:{"to_s","to_str"})register_method(r,cls,name,0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::string(s.ptr()->text);});
        register_method(r,cls,"absolute?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(!field(s,"scheme").is_nil());});
        register_method(r,cls,"relative?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(field(s,"scheme").is_nil());});
        register_method(r,cls,"request_uri",0,0,[](auto&,auto const& s,auto const&,auto const&){auto path=field(s,"path").to_s();if(path.empty())path="/";auto q=field(s,"query");if(!q.is_nil())path+="?"+q.as_string();return Value::string(std::move(path));});
        register_method(r,cls,"==",1,1,[](auto&,auto const& s,auto const& a,auto const&){return Value(a[0].is_object()&&a[0].class_name().starts_with("URI::")&&s.ptr()->text==a[0].ptr()->text);});
    }
}
namespace cal = std::chrono;
inline constexpr std::int64_t days_min=-719162, days_max=2932896; // Gregorian years 1..9999.
inline cal::year_month_day civil(std::int64_t days) {
    if(days<days_min||days>days_max)throw Error("Date outside Gregorian years 1..9999","RangeError");
    return cal::year_month_day(cal::sys_days(cal::days(days)));
}
inline std::int64_t civil_days(std::int64_t y,std::int64_t m,std::int64_t d) {
    if(y<1||y>9999||m<1||m>12||d<1||d>31)throw Error("invalid date","Date::Error");
    cal::year_month_day date{cal::year(static_cast<int>(y)),cal::month(static_cast<unsigned>(m)),cal::day(static_cast<unsigned>(d))};
    if(!date.ok())throw Error("invalid date","Date::Error");
    return cal::sys_days(date).time_since_epoch().count();
}
inline std::string fixed_width(unsigned n,unsigned width){
    auto s=std::to_string(n);if(s.size()<width)s.insert(0,width-s.size(),'0');return s;
}
inline std::string date_iso(std::int64_t days){
    auto d=civil(days);return fixed_width(unsigned(int(d.year())),4)+"-"+fixed_width(unsigned(d.month()),2)+"-"+fixed_width(unsigned(d.day()),2);
}
inline std::int64_t iso_date_days(std::string_view s) {
    if(s.size()!=10||s[4]!='-'||s[7]!='-')throw Error("expected YYYY-MM-DD","Date::Error");
    auto num=[&](std::size_t p,std::size_t n){int v=0;for(auto c:s.substr(p,n)){if(!ascii_digit(c))throw Error("invalid ISO date","Date::Error");v=v*10+c-'0';}return v;};
    return civil_days(num(0,4),num(5,2),num(8,2));
}
inline Value date_value(std::int64_t days){
    civil(days);auto d=Value::instance("Date");field_set(d,"days",Value(days));return d;
}
inline std::int64_t date_days(const Value& s){return field(s,"days").as_int();}
inline std::int64_t date_add(std::int64_t d,std::int64_t by){
    if(by<days_min-d||by>days_max-d)throw Error("date outside supported range","RangeError");
    return d+by;
}
inline void load_date(Registry& r){
    klass(r,"Date");klass(r,"Date::Error");
    auto new_date=[](auto&,auto const&,auto const& a,auto const&){return date_value(civil_days(a.empty()?1:a[0].as_int(),a.size()<2?1:a[1].as_int(),a.size()<3?1:a[2].as_int()));};
    register_class_method(r,"Date","new",0,3,new_date);register_class_method(r,"Date","civil",0,3,new_date);
    register_class_method(r,"Date","parse",1,1,[](auto&,auto const&,auto const& a,auto const&){return date_value(iso_date_days(str(a[0])));});
    register_both(r,"Date","iso8601",0,1,[](auto&,auto const& self,auto const& a,auto const&){if(self.is_class()){arity(a,1,1);return date_value(iso_date_days(str(a[0])));}arity(a,0,0);return Value::string(date_iso(date_days(self)));});
    register_both(r,"Date","jd",0,1,[](auto&,auto const& s,auto const& a,auto const&){
        if(!s.is_class()){arity(a,0,0);return Value(date_days(s)+2440588);}
        arity(a,1,1);auto n=a[0].as_int();if(n<days_min+2440588||n>days_max+2440588)throw Error("Julian day outside supported range","RangeError");return date_value(n-2440588);});
    register_class_method(r,"Date","today",0,0,[](auto& c,auto const&,auto const&,auto const&){require_capability(c,Capability::Clock);return date_value(cal::floor<cal::days>(cal::system_clock::now()).time_since_epoch().count());});
    for(auto name:{"gregorian_leap?","leap?"})register_both(r,"Date",name,0,1,[](auto&,auto const& s,auto const& a,auto const&){
        std::int64_t y;if(s.is_class()){arity(a,1,1);y=a[0].as_int();}else{arity(a,0,0);y=int(civil(date_days(s)).year());}return Value(y%4==0&&(y%100!=0||y%400==0));});
    for(auto name:{"year","month","mon","day","mday","yday","wday","cwday","mjd"}){
        std::string n=name;
        register_method(r,"Date",n,0,0,[n](auto&,auto const& s,auto const&,auto const&){auto days=date_days(s);auto d=civil(days);
            if(n=="year")return Value(int(d.year()));
            if(n=="month"||n=="mon")return Value(int(unsigned(d.month())));
            if(n=="day"||n=="mday")return Value(int(unsigned(d.day())));
            if(n=="yday")return Value(days-civil_days(int(d.year()),1,1)+1);
            if(n=="mjd")return Value(days+40587);
            auto weekday=cal::weekday(cal::sys_days(cal::days(days)));
            return Value(int(n=="cwday"?weekday.iso_encoding():weekday.c_encoding()));});
    }
    for(auto name:{"sunday?","monday?","tuesday?","wednesday?","thursday?","friday?","saturday?"}){
        static const std::string_view names[]={"sunday?","monday?","tuesday?","wednesday?","thursday?","friday?","saturday?"};auto day=std::find(std::begin(names),std::end(names),name)-std::begin(names);
        register_method(r,"Date",name,0,0,[day](auto&,auto const& s,auto const&,auto const&){return Value(cal::weekday(cal::sys_days(cal::days(date_days(s)))).c_encoding()==static_cast<unsigned>(day));});}
    for(auto name:{"to_s","inspect","iso8601","rfc3339"}) {
        if(std::string_view(name)=="iso8601")continue;
        register_method(r,"Date",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::string(date_iso(date_days(s)));});
    }
    register_method(r,"Date","+",1,1,[](auto&,auto const& s,auto const& a,auto const&){return date_value(date_add(date_days(s),a[0].as_int()));});
    register_method(r,"Date","-",1,1,[](auto&,auto const& s,auto const& a,auto const&){
        if(a[0].class_name()=="Date")return Value(date_days(s)-date_days(a[0]));
        auto n=a[0].as_int();
        if(n==std::numeric_limits<std::int64_t>::min())throw Error("date outside range","RangeError");
        return date_value(date_add(date_days(s),-n));});
    for(auto name:{"next","succ","next_day"})register_method(r,"Date",name,0,1,[](auto&,auto const& s,auto const& a,auto const&){return date_value(date_add(date_days(s),a.empty()?1:a[0].as_int()));});
    register_method(r,"Date","prev_day",0,1,[](auto&,auto const& s,auto const& a,auto const&){auto n=a.empty()?1:a[0].as_int();if(n==std::numeric_limits<std::int64_t>::min())throw Error("date outside range","RangeError");return date_value(date_add(date_days(s),-n));});
    for(auto name:{"==","eql?","<=>","<","<=",">",">="}){
        std::string op=name;register_method(r,"Date",op,1,1,[op](auto&,auto const& s,auto const& a,auto const&){
            if(a[0].class_name()!="Date"){if(op=="=="||op=="eql?")return Value(false);if(op=="<=>")return Value{};throw Error("expected Date","ArgumentError");}
            auto x=date_days(s),y=date_days(a[0]);if(op=="<=>")return Value(x<y?-1:x>y?1:0);
            return Value(op=="=="||op=="eql?"?x==y:op=="<"?x<y:op=="<="?x<=y:op==">"?x>y:x>=y);});}
}
inline constexpr std::int64_t time_min=days_min*86400,time_max=days_max*86400+86399;
inline Value time_value(std::int64_t seconds,std::int64_t micros=0){
    if(seconds<time_min||seconds>time_max||micros<0||micros>=1000000)throw Error("Time outside supported UTC range","RangeError");
    auto v=Value::instance("Time");field_set(v,"seconds",Value(seconds));field_set(v,"micros",Value(micros));return v;
}
inline std::int64_t time_seconds(const Value& s){return field(s,"seconds").as_int();}
inline std::int64_t time_micros(const Value& s){return field(s,"micros").as_int();}
inline std::pair<std::int64_t,std::int64_t> time_parts(const Value& s){
    auto sec=time_seconds(s);auto day=sec/86400,tod=sec%86400;if(tod<0){--day;tod+=86400;}return {day,tod};
}
inline std::string time_iso(const Value& s,unsigned precision=0){
    auto [day,tod]=time_parts(s);auto result=date_iso(day)+"T"+fixed_width(unsigned(tod/3600),2)+":"+fixed_width(unsigned(tod/60%60),2)+":"+fixed_width(unsigned(tod%60),2);
    if(precision){result+='.';auto us=fixed_width(unsigned(time_micros(s)),6);if(precision<=6)result+=us.substr(0,precision);else{result+=us;result.append(precision-6,'0');}}
    return result+"Z";
}
inline Value time_parse(std::string_view s){
    if(s.size()<20||(s[10]!='T'&&s[10]!=' ')||s[13]!=':'||s[16]!=':')throw Error("expected ISO8601 UTC timestamp","ArgumentError");
    auto day=iso_date_days(s.substr(0,10));
    auto num=[&](std::size_t p,std::size_t n){int v=0;for(auto c:s.substr(p,n)){if(!ascii_digit(c))throw Error("invalid ISO time","ArgumentError");v=v*10+c-'0';}return v;};
    auto h=num(11,2),m=num(14,2),sec=num(17,2);if(h>23||m>59||sec>59)throw Error("invalid clock time","ArgumentError");
    std::size_t at=19;int micros=0;unsigned digits=0;
    if(s[at]=='.'){++at;while(at<s.size()&&ascii_digit(s[at])){if(digits<6)micros=micros*10+s[at]-'0';++digits;++at;}if(!digits)throw Error("missing ISO time fraction","ArgumentError");while(digits<6){micros*=10;++digits;}}
    auto zone=s.substr(at);int offset=0;
    if(zone!="Z"&&zone!="z"){
        if(zone.size()!=6||(zone.front()!='+'&&zone.front()!='-')||zone[3]!=':')throw Error("explicit ISO8601 time zone required","ArgumentError");
        auto zh=num(at+1,2),zm=num(at+4,2);if(zh>23||zm>59)throw Error("invalid zone offset","ArgumentError");offset=(zh*3600+zm*60)*(zone.front()=='-'?-1:1);
    }
    return time_value(day*86400+h*3600+m*60+sec-offset,micros);
}
inline Value time_from_float(double t) {
    if(!std::isfinite(t)||t<static_cast<double>(time_min)||t>=static_cast<double>(time_max)+1)throw Error("Time outside supported UTC range","RangeError");
    auto seconds=std::floor(t);auto micros=std::llround((t-seconds)*1000000.);
    if(micros==1000000){++seconds;micros=0;}
    return time_value(static_cast<std::int64_t>(seconds),micros);
}
inline void load_time(Registry& r){
    klass(r,"Time");
    register_class_method(r,"Time","now",0,0,[](auto& c,auto const&,auto const&,auto const&){require_capability(c,Capability::Clock);auto n=cal::duration_cast<cal::microseconds>(cal::system_clock::now().time_since_epoch()).count();
        auto sec=n/1000000,us=n%1000000;if(us<0){--sec;us+=1000000;}return time_value(sec,us);});
    register_class_method(r,"Time","at",1,2,[](auto&,auto const&,auto const& a,auto const&){
        if(a[0].class_name()=="Time"){arity(a,1,1);return time_value(time_seconds(a[0]),time_micros(a[0]));}
        return time_from_float(a[0].as_double()+(a.size()==2?a[1].as_double()/1000000.:0.));});
    auto create=[](auto&,auto const&,auto const& a,auto const&){auto days=civil_days(a[0].as_int(),a.size()>1?a[1].as_int():1,a.size()>2?a[2].as_int():1);
        auto h=a.size()>3?a[3].as_int():0,m=a.size()>4?a[4].as_int():0;auto sec=a.size()>5?a[5].as_double():0.;
        if(h<0||h>23||m<0||m>59||!(sec>=0&&sec<60))throw Error("invalid UTC clock time","ArgumentError");
        auto integral=static_cast<int>(sec);return time_value(days*86400+h*3600+m*60+integral,static_cast<std::int64_t>((sec-integral)*1000000.));};
    register_both(r,"Time","utc",0,6,[create](auto& c,auto const& s,auto const& a,auto const& b){if(!s.is_class()){arity(a,0,0);return s;}arity(a,1,6);return create(c,s,a,b);});
    register_class_method(r,"Time","gm",1,6,create);
    for(auto name:{"parse","iso8601","xmlschema","rfc3339"}){
        std::string op=name;
        register_both(r,"Time",op,0,1,[op](auto&,auto const& s,auto const& a,auto const&){
            if(s.is_class()){arity(a,1,1);return time_parse(str(a[0]));}
            if(op=="parse")throw Error("undefined Time#parse","NoMethodError");
            return Value::string(time_iso(s,a.empty()?0:static_cast<unsigned>(size_arg(a[0],9))));});}
    for(auto name:{"to_i","tv_sec"})register_method(r,"Time",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(time_seconds(s));});
    register_method(r,"Time","to_f",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(double(time_seconds(s))+double(time_micros(s))/1000000.);});
    for(auto name:{"usec","tv_usec","nsec"}){bool ns=std::string_view(name)=="nsec";register_method(r,"Time",name,0,0,[ns](auto&,auto const& s,auto const&,auto const&){return Value(time_micros(s)*(ns?1000:1));});}
    for(auto name:{"year","month","mon","day","mday","hour","min","sec","yday","wday"}){
        std::string n=name;
        register_method(r,"Time",n,0,0,[n](auto&,auto const& s,auto const&,auto const&){auto [days,tod]=time_parts(s);auto d=civil(days);
            if(n=="hour")return Value(tod/3600);
            if(n=="min")return Value(tod/60%60);
            if(n=="sec")return Value(tod%60);
            if(n=="year")return Value(int(d.year()));
            if(n=="month"||n=="mon")return Value(int(unsigned(d.month())));
            if(n=="day"||n=="mday")return Value(int(unsigned(d.day())));
            if(n=="yday")return Value(days-civil_days(int(d.year()),1,1)+1);
            return Value(static_cast<int>(cal::weekday(cal::sys_days(cal::days(days))).c_encoding()));});}
    register_method(r,"Time","utc?",0,0,[](auto&,auto const&,auto const&,auto const&){return Value(true);});
    register_method(r,"Time","utc_offset",0,0,[](auto&,auto const&,auto const&,auto const&){return Value(0);});
    register_method(r,"Time","zone",0,0,[](auto&,auto const&,auto const&,auto const&){return Value::string("UTC");});
    register_method(r,"Time","getutc",0,0,[](auto&,auto const& s,auto const&,auto const&){return time_value(time_seconds(s),time_micros(s));});
    for(auto name:{"to_s","inspect"})register_method(r,"Time",name,0,0,[](auto&,auto const& s,auto const&,auto const&){auto t=time_iso(s);t[10]=' ';t.pop_back();return Value::string(t+" UTC");});
    for(auto name:{"+","-"}){bool plus=std::string_view(name)=="+";register_method(r,"Time",name,1,1,[plus](auto&,auto const& s,auto const& a,auto const&){
        if(!plus&&a[0].class_name()=="Time")return Value(double(time_seconds(s)-time_seconds(a[0]))+double(time_micros(s)-time_micros(a[0]))/1000000.);
        return time_from_float(double(time_seconds(s))+double(time_micros(s))/1000000.+(plus?1.:-1.)*a[0].as_double());});}
}
namespace fs=std::filesystem;
inline fs::path path_arg(const Value& v){
    if(v.class_name()=="Pathname")return fs::path(v.ptr()->text);
    auto s=str(v);if(s.find('\0')!=s.npos)throw Error("path contains null byte","ArgumentError");return fs::path(s);
}
inline Value pathname(fs::path p){auto v=Value::instance("Pathname");v.ptr()->text=p.string();return v;}
inline std::string bounded_read(NativeContext& c,const fs::path& path) {
    require_capability(c,Capability::Filesystem);
    // Do not block on FIFOs/devices: this bounded reader accepts regular files only.
    if(!fs::is_regular_file(path))throw Error("expected regular file","IOError");
    auto size=fs::file_size(path);check_size(size);std::ifstream in(path,std::ios::binary);if(!in)throw Error("cannot open file","IOError");
    std::string out;std::array<char,4096> buf{};
    while(in){c.tick();in.read(buf.data(),static_cast<std::streamsize>(buf.size()));auto n=static_cast<std::size_t>(in.gcount());if(n>text_limit-out.size())throw Error("file exceeds limit","RangeError");out.append(buf.data(),n);}
    if(!in.eof())throw Error("file read failed","IOError");
    return out;
}
inline void load_pathname(Registry& r){
    klass(r,"Pathname");
    register_class_method(r,"Pathname","new",1,1,[](auto&,auto const&,auto const& a,auto const&){return pathname(path_arg(a[0]));});
    if(!r.find_global("Pathname"))r.global("Pathname",[](auto&,auto const&,auto const& a,auto const&){arity(a,1,1);return pathname(path_arg(a[0]));});
    for(auto name:{"to_s","to_path"})register_method(r,"Pathname",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::string(s.ptr()->text);});
    register_method(r,"Pathname","basename",0,0,[](auto&,auto const& s,auto const&,auto const&){return pathname(path_arg(s).filename());});
    register_method(r,"Pathname","dirname",0,0,[](auto&,auto const& s,auto const&,auto const&){auto p=path_arg(s).parent_path();return pathname(p.empty()?fs::path("."):p);});
    register_method(r,"Pathname","extname",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::string(path_arg(s).extension().string());});
    register_method(r,"Pathname","cleanpath",0,0,[](auto&,auto const& s,auto const&,auto const&){auto p=path_arg(s).lexically_normal();return pathname(p.empty()?fs::path("."):p);});
    register_method(r,"Pathname","join",0,any_arity,[](auto&,auto const& s,auto const& a,auto const&){auto p=path_arg(s);for(auto const& x:a)p/=path_arg(x);return pathname(p.lexically_normal());});
    for(auto name:{"+","/"})register_method(r,"Pathname",name,1,1,[](auto&,auto const& s,auto const& a,auto const&){return pathname((path_arg(s)/path_arg(a[0])).lexically_normal());});
    register_method(r,"Pathname","relative_path_from",1,1,[](auto&,auto const& s,auto const& a,auto const&){auto p=path_arg(s).lexically_relative(path_arg(a[0]));if(p.empty())throw Error("incompatible path roots","ArgumentError");return pathname(p);});
    for(auto name:{"absolute?","relative?"}){bool absolute=std::string_view(name)=="absolute?";
        register_method(r,"Pathname",name,0,0,[absolute](auto&,auto const& s,auto const&,auto const&){return Value(path_arg(s).is_absolute()==absolute);});}
    register_method(r,"Pathname","root?",0,0,[](auto&,auto const& s,auto const&,auto const&){auto p=path_arg(s);return Value(p.is_absolute()&&p==p.root_path());});
    for(auto name:{"exist?","file?","directory?","symlink?"}){
        std::string op=name;register_method(r,"Pathname",op,0,0,[op](auto& c,auto const& s,auto const&,auto const&){require_capability(c,Capability::Filesystem);auto p=path_arg(s);
            return Value(op=="exist?"?fs::exists(p):op=="file?"?fs::is_regular_file(p):op=="directory?"?fs::is_directory(p):fs::is_symlink(p));});}
    register_method(r,"Pathname","read",0,0,[](auto& c,auto const& s,auto const&,auto const&){return Value::string(bounded_read(c,path_arg(s)));});
    register_method(r,"Pathname","expand_path",0,1,[](auto& c,auto const& s,auto const& a,auto const&){require_capability(c,Capability::Filesystem);auto p=path_arg(s);
        if(!p.is_absolute())p=(a.empty()?fs::current_path():fs::absolute(path_arg(a[0])))/p;
        return pathname(p.lexically_normal());});
    register_method(r,"Pathname","realpath",0,0,[](auto& c,auto const& s,auto const&,auto const&){require_capability(c,Capability::Filesystem);return pathname(fs::canonical(path_arg(s)));});
    register_method(r,"Pathname","entries",0,0,[](auto& c,auto const& s,auto const&,auto const&){require_capability(c,Capability::Filesystem);Args out{pathname("."),pathname("..")};
        for(auto const& entry:fs::directory_iterator(path_arg(s))){c.tick();collection_limit(c,out.size()+1);out.push_back(pathname(entry.path().filename()));}return Value::array(std::move(out));});
    register_method(r,"Pathname","==",1,1,[](auto&,auto const& s,auto const& a,auto const&){return Value(a[0].class_name()=="Pathname"&&s.ptr()->text==a[0].ptr()->text);});
}
inline void load_fileutils(Registry& r){
    klass(r,"FileUtils",true);
    for(auto name:{"pwd","getwd"})register_method(r,"FileUtils",name,0,0,[](auto& c,auto const&,auto const&,auto const&){require_capability(c,Capability::Filesystem);return Value::string(fs::current_path().string());});
    register_method(r,"FileUtils","mkdir_p",1,1,[](auto& c,auto const&,auto const& a,auto const&){require_capability(c,Capability::Filesystem);Args arr=a[0].is_array()?a[0].array_items():Args{a[0]};for(auto const& item:arr){c.tick();fs::create_directories(path_arg(item));}return Value::array(arr);});
    register_method(r,"FileUtils","mkdir",1,1,[](auto& c,auto const&,auto const& a,auto const&){require_capability(c,Capability::Filesystem);Args arr=a[0].is_array()?a[0].array_items():Args{a[0]};for(auto const& item:arr){c.tick();if(!fs::create_directory(path_arg(item)))throw Error("directory already exists","Errno::EEXIST");}return Value::array(arr);});
    register_method(r,"FileUtils","cp",2,2,[](auto& c,auto const&,auto const& a,auto const&){require_capability(c,Capability::Filesystem);auto from=path_arg(a[0]),to=path_arg(a[1]);if(fs::is_directory(to))to/=from.filename();
        if(!fs::is_regular_file(from))throw Error("copy expects regular file","IOError");
        if(fs::file_size(from)>text_limit)throw Error("copy file exceeds limit","RangeError");
        fs::copy_file(from,to,fs::copy_options::overwrite_existing);
        return Value{};});
    register_method(r,"FileUtils","rmdir",1,1,[](auto& c,auto const&,auto const& a,auto const&){require_capability(c,Capability::Filesystem);Args arr=a[0].is_array()?a[0].array_items():Args{a[0]};
        for(auto const& item:arr){c.tick();auto p=path_arg(item);if(!fs::is_directory(fs::symlink_status(p))||!fs::remove(p))throw Error("not an empty directory","SystemCallError");}return Value{};});
}

}
inline void install_stdlib(Registry& r){
    using namespace stdlib_detail;
    r.feature("base64",load_base64);r.feature("json",load_json);r.feature("csv",load_csv);
    for(auto name:{"digest","digest/md5","digest/sha1","digest/sha2"})r.feature(name,load_digest);
    r.feature("shellwords",load_shellwords);r.feature("cgi",load_cgi);r.feature("abbrev",load_abbrev);
    r.feature("set",load_set);r.feature("prime",load_prime);r.feature("securerandom",load_securerandom);
    r.feature("stringio",load_stringio);r.feature("math",load_math);r.feature("uri",load_uri);r.feature("date",load_date);r.feature("time",load_time);r.feature("pathname",load_pathname);r.feature("fileutils",load_fileutils);
    load_time(r);
    load_math(r); // Math is part of Ruby core; also allow the explicit feature.
}
}
#endif
