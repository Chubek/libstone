#pragma once
#include "extens1bl.h"
#include "schema.hpp"
#include <set>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace ex1 {
constexpr size_t max_bytes=1024*1024, max_args=64, max_functions=4096, max_name=127;
struct Failure : std::runtime_error {
    ex1_status status;
    Failure(ex1_status s, const std::string& msg):std::runtime_error(msg),status(s){}
};
[[noreturn]] inline void fail(ex1_status s,const std::string& msg){throw Failure(s,msg);}
inline bool valid_type(ex1_type t){return t>=EX1_NIL&&t<=EX1_STRING;}
inline bool container(ex1_type t){return t==EX1_LIST||t==EX1_MAP;}
struct Budget {
    size_t nodes=0,bytes=0;
    void add(size_t n=0){if(++nodes>4096||n>max_bytes-bytes)fail(EX1_LIMIT,"tree budget exceeded");bytes+=n;}
    void key(size_t n){if(n>max_bytes-bytes)fail(EX1_LIMIT,"tree byte budget exceeded");bytes+=n;}
};
struct Value {
    ex1_type type=EX1_NIL;
    bool b=false; int64_t i=0; double f=0; std::string s;
    std::vector<Value> items;
    std::vector<std::string> keys;
    static Value copy(const ex1_value& v){
        Value x; x.type=v.type;
        switch(v.type){
        case EX1_NIL: break;
        case EX1_BOOL: if(v.as.boolean!=0&&v.as.boolean!=1) fail(EX1_TYPE,"invalid Boolean"); x.b=v.as.boolean!=0; break;
        case EX1_I64: x.i=v.as.i64; break;
        case EX1_F64: if(!std::isfinite(v.as.f64))fail(EX1_TYPE,"nonfinite float");x.f=v.as.f64;break;
        case EX1_STRING:
            if(v.as.string.size>max_bytes)fail(EX1_LIMIT,"string limit exceeded");
            if(!v.as.string.data&&v.as.string.size)fail(EX1_INVALID,"null string");
            x.s.assign(v.as.string.data?v.as.string.data:"",v.as.string.size);break;
        default:fail(EX1_TYPE,"unknown value tag");
        }
        return x;
    }
    ex1_value view()const noexcept{
        ex1_value v{};v.type=type;
        switch(type){
        case EX1_NIL:break;
        case EX1_BOOL:v.as.boolean=b;break;
        case EX1_I64:v.as.i64=i;break;
        case EX1_F64:v.as.f64=f;break;
        case EX1_STRING:v.as.string={s.data(),s.size()};break;
        case EX1_LIST:case EX1_MAP:break;
        }
        return v;
    }
    static Value text(std::string_view s){ex1_value v{};v.type=EX1_STRING;v.as.string={s.data(),s.size()};return copy(v);}
};
inline void check_type(const Value& v,const Schema& s){
    if(v.type!=s.type)fail(EX1_TYPE,"value does not match "+schema_name(s));
}
Value copy_tree(const ex1_tree&,const Schema&,Budget&);
struct TreeView {
    ex1_tree root{};
    std::vector<TreeView> owned;
    std::vector<ex1_tree> views;
    std::vector<ex1_string> keys;
    explicit TreeView(const Value& v){
        root.value=v.view();
        owned.reserve(v.items.size());views.reserve(v.items.size());
        for(const auto& child:v.items)owned.emplace_back(child);
        for(const auto& child:owned)views.push_back(child.root);
        for(const auto& k:v.keys)keys.push_back({k.data(),k.size()});
        root.count=views.size();root.items=views.empty()?nullptr:views.data();
        root.keys=keys.empty()?nullptr:keys.data();
    }
    TreeView(TreeView&&)=default;
    TreeView(const TreeView&)=delete;
};
struct Function {
    std::vector<Schema> params;
    Schema result;
    ex1_callback callback=nullptr;
    ex1_tree_callback tree_callback=nullptr;
    void* user=nullptr;
    std::string signature;
};
using Registry=std::map<std::string,Function,std::less<>>;
struct Backend {
    virtual ~Backend()=default;
    virtual Value eval(std::string_view,const Schema* =nullptr)=0;
};
const Function& lookup(const Registry&,std::string_view,size_t);
inline Value signature(const Registry& r,std::string_view name){
    auto it=r.find(name);if(it==r.end())fail(EX1_INVALID,"unknown extension function");
    return Value::text(it->second.signature);
}
inline Value catalogue(const Registry& r){
    Value out;out.type=EX1_LIST;
    if(r.size()>=4096)fail(EX1_LIMIT,"catalogue exceeds tree node budget");
    for(const auto& [name,fn]:r){(void)fn;out.items.push_back(Value::text(name));}
    return out;
}
Value invoke(const Function&,ex1_language,const std::vector<Value>&);
#ifdef EX1_CCAMR_ENABLED
std::unique_ptr<Backend> make_ccamr(const Registry&);
#endif
#ifdef EX1_LAZULI_ENABLED
std::unique_ptr<Backend> make_lazuli(const Registry&);
#endif
#ifdef EX1_XTL_ENABLED
std::unique_ptr<Backend> make_xtl(const Registry&);
#endif
#ifdef EX1_TILLY_ENABLED
std::unique_ptr<Backend> make_tilly(const Registry&);
#endif
#ifdef EX1_MULL_ENABLED
std::unique_ptr<Backend> make_mull(const Registry&);
#endif

}
