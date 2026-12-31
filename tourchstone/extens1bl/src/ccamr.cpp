#include "internal.hpp"
#include <ccamr/embed.hpp>
#include <ccamr/vm.hpp>
namespace ex1 { namespace {
Value decode(const ccamr::Value& v){
    ex1_value w{};
    if(v.is_nil())w.type=EX1_NIL;
    else if(auto p=v.as_boolean()){w.type=EX1_BOOL;w.as.boolean=*p;}
    else if(auto p=v.as_integer()){w.type=EX1_I64;w.as.i64=*p;}
    else if(auto p=v.as_float()){w.type=EX1_F64;w.as.f64=*p;}
    else if(auto p=v.as_string()){w.type=EX1_STRING;w.as.string={p->data(),p->size()};}
    else fail(EX1_TYPE,"unsupported CCAMR value");
    return Value::copy(w);
}
ccamr::Value encode(const Value& v){
    switch(v.type){
    case EX1_NIL:return {};
    case EX1_BOOL:return ccamr::Value(v.b);
    case EX1_I64:return ccamr::Value(v.i);
    case EX1_F64:return ccamr::Value(v.f);
    case EX1_STRING:return ccamr::Value(v.s);
    }fail(EX1_TYPE,"unsupported value");
}
constexpr auto key="extens1bl.private.registry";
ccamr::Value bridge(ccamr::State& state,std::span<const ccamr::Value> a,ccamr::Span where){
    try{
        const auto* entry=state.find_value(key);
        if(!entry||!entry->as_light_userdata())fail(EX1_NATIVE,"missing registry");
        auto* r=reinterpret_cast<const Registry*>(static_cast<std::uintptr_t>(*entry->as_light_userdata()));
        if(a.empty()||!a[0].as_string())fail(EX1_TYPE,"extension name must be a string");
        const auto& fn=lookup(*r,*a[0].as_string(),a.size()-1);
        std::vector<Value> args;args.reserve(a.size()-1);
        for(size_t i=1;i<a.size();++i)args.push_back(decode(a[i]));
        return encode(invoke(fn,EX1_CCAMR,args));
    }catch(const std::exception& e){throw ccamr::Error(where,e.what());}
}
class Lua final:public Backend{
    ccamr::Engine engine;
public:
    explicit Lua(const Registry& r){
        auto reg=engine.register_value(key,ccamr::Value(static_cast<ccamr::LightUserdata>(reinterpret_cast<std::uintptr_t>(&r))));
        if(!reg.ok())fail(EX1_NATIVE,reg.message);
        reg=engine.register_function("extens1bl",bridge);
        if(!reg.ok())fail(EX1_NATIVE,reg.message);
    }
    Value eval(std::string_view text)override{
        ccamr::ExecResult result;
        try{result=ccamr::run_retained(*engine.state(),text);}
        catch(const std::exception& e){fail(EX1_SCRIPT,e.what());}
        return decode(result.value());
    }
};
}
std::unique_ptr<Backend> make_ccamr(const Registry& r){return std::make_unique<Lua>(r);}
}
