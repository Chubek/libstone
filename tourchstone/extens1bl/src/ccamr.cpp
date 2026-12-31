#include "internal.hpp"
#include "ccamr_values.hpp"
#include <ccamr/embed.hpp>
#include <ccamr/vm.hpp>
namespace ex1 { namespace {
using namespace ccamr_values;
constexpr auto key="extens1bl.private.registry";
const Registry& registry(ccamr::State& state){
    const auto* entry=state.find_value(key);
    if(!entry||!entry->as_light_userdata())fail(EX1_NATIVE,"missing registry");
    return *reinterpret_cast<const Registry*>(static_cast<std::uintptr_t>(*entry->as_light_userdata()));
}
ccamr::Value describe_lua(ccamr::State& state,std::span<const ccamr::Value> a,ccamr::Span where){
    try{
        if(a.size()!=1||!a[0].as_string())fail(EX1_TYPE,"expected extension name");
        return encode(state,signature(registry(state),*a[0].as_string()));
    }catch(const std::exception& e){throw ccamr::Error(where,e.what());}
}
ccamr::Value list_lua(ccamr::State& state,std::span<const ccamr::Value> a,ccamr::Span where){
    try{
        if(!a.empty())fail(EX1_TYPE,"catalogue takes no arguments");
        return encode(state,catalogue(registry(state)));
    }catch(const std::exception& e){throw ccamr::Error(where,e.what());}
}
ccamr::Value bridge(ccamr::State& state,std::span<const ccamr::Value> a,ccamr::Span where){
    try{
        const auto& r=registry(state);
        if(a.empty()||!a[0].as_string())fail(EX1_TYPE,"extension name must be a string");
        const auto& fn=lookup(r,*a[0].as_string(),a.size()-1);
        std::vector<Value> args;args.reserve(a.size()-1);
        Budget budget;
        for(size_t i=1;i<a.size();++i)args.push_back(decode(a[i],&fn.params[i-1],budget));
        return encode(state,invoke(fn,EX1_CCAMR,args));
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
        reg=engine.register_function("extens1bl_signature",describe_lua);
        if(!reg.ok())fail(EX1_NATIVE,reg.message);
        reg=engine.register_function("extens1bl_list",list_lua);
        if(!reg.ok())fail(EX1_NATIVE,reg.message);
    }
    Value eval(std::string_view text,const Schema* schema)override{
        ccamr::ExecResult result;
        try{result=ccamr::run_retained(*engine.state(),text);}
        catch(const std::exception& e){fail(EX1_SCRIPT,e.what());}
        Budget budget;return decode(result.value(),schema,budget);
    }
};
}
std::unique_ptr<Backend> make_ccamr(const Registry& r){return std::make_unique<Lua>(r);}
}
