#include "internal.hpp"
#include <LibDSL.hpp>
namespace ex1 { namespace {
// MuLL numbers are binary64. Never silently narrow an int64 at the boundary.
int64_t as_i64(double x) {
    if (!std::isfinite(x) || std::trunc(x)!=x || x < -0x1p63 || x >= 0x1p63)
        fail(EX1_TYPE,"MuLL number is not an in-range integral i64");
    return static_cast<int64_t>(x);
}
double as_number(int64_t x) {
    double n = static_cast<double>(x);
    if (n >= 0x1p63 || as_i64(n)!=x) fail(EX1_TYPE,"i64 cannot be represented exactly as a MuLL number");
    return n;
}
Value decode(const mull::Value& v,const Schema* schema,Budget& budget) {
    Value out; auto type=v.type();
    if (type=="nil") out.type=EX1_NIL;
    else if (type=="bool") {out.type=EX1_BOOL;out.b=v.truth();}
    else if (type=="number") {
        if(schema && schema->type==EX1_I64) {out.type=EX1_I64;out.i=as_i64(v.number());}
        else {out.type=EX1_F64;out.f=v.number();}
    } else if (type=="string") {out.type=EX1_STRING;out.s=v.string();}
    else if (schema && schema->type==EX1_LIST && type=="list") {
        out.type=EX1_LIST;budget.add();auto& a=v.list();
        if(a.size()>4096-budget.nodes)fail(EX1_LIMIT,"tree node budget exceeded");
        for(auto& child:a)out.items.push_back(decode(child,schema->item.get(),budget));return out;
    } else if (schema && schema->type==EX1_MAP && type=="record") {
        out.type=EX1_MAP;budget.add();auto& a=v.object();
        if(a.size()>4096-budget.nodes)fail(EX1_LIMIT,"tree node budget exceeded");
        for(auto& [key,child]:a){budget.key(key.size());out.keys.push_back(key);out.items.push_back(decode(child,schema->item.get(),budget));}return out;
    } else fail(EX1_TYPE,"unsupported MuLL value or tree shape");
    if(schema)check_type(out,*schema);
    budget.add(out.s.size());return out;
}
mull::Value encode(const Value& v) {
    switch(v.type) {
    case EX1_NIL:return {};
    case EX1_BOOL:return mull::Value(v.b);
    case EX1_I64:return mull::Value(as_number(v.i));
    case EX1_F64:return mull::Value(v.f);
    case EX1_STRING:return mull::Value(v.s);
    case EX1_LIST:{mull::Value::List list;for(auto& x:v.items)list.push_back(encode(x));return mull::Value(std::move(list));}
    case EX1_MAP:{mull::Value::Object map;for(size_t i=0;i<v.items.size();++i)map.emplace(v.keys[i],encode(v.items[i]));return mull::Value(std::move(map));}
    }
    fail(EX1_TYPE,"unsupported MuLL value");
}
class MuLL final : public Backend {
    mull::Runtime engine{std::vector<std::filesystem::path>{}};
public:
    explicit MuLL(const Registry& r) {
        engine.define("extens1bl",mull::Value(mull::Value::Native([&r](const auto& a){
            if(a.empty()||a[0].type()!="string")fail(EX1_TYPE,"expected extension name");
            auto& fn=lookup(r,a[0].string(),a.size()-1);
            Budget budget;std::vector<Value> args;
            for(size_t i=1;i<a.size();++i)args.push_back(decode(a[i],&fn.params[i-1],budget));
            return encode(invoke(fn,EX1_MULL,args));
        })));
        engine.define("extens1bl_signature",mull::Value(mull::Value::Native([&r](const auto& a){
            mull::arity(a,1);return encode(signature(r,a[0].string()));
        })));
        engine.define("extens1bl_list",mull::Value(mull::Value::Native([&r](const auto& a){
            mull::arity(a,0);return encode(catalogue(r));
        })));
    }
    Value eval(std::string_view source,const Schema* schema) override {
        mull::Value result;
        try{result=engine.run(source,"<extens1bl>");}
        catch(const std::exception& e){fail(EX1_SCRIPT,e.what());}
        Budget budget;return decode(result,schema,budget);
    }
};
}
std::unique_ptr<Backend> make_mull(const Registry& r){return std::make_unique<MuLL>(r);}
}
