#include "internal.hpp"
#include <ccamr/embed.hpp>
#include <ccamr/vm.hpp>
namespace ex1 { namespace {
Value scalar(const ccamr::Value& v){
    ex1_value w{};
    if(v.is_nil())w.type=EX1_NIL;
    else if(auto p=v.as_boolean()){w.type=EX1_BOOL;w.as.boolean=*p;}
    else if(auto p=v.as_integer()){w.type=EX1_I64;w.as.i64=*p;}
    else if(auto p=v.as_float()){w.type=EX1_F64;w.as.f64=*p;}
    else if(auto p=v.as_string()){w.type=EX1_STRING;w.as.string={p->data(),p->size()};}
    else fail(EX1_TYPE,"unsupported CCAMR value");
    return Value::copy(w);
}
Value decode(const ccamr::Value& v,const Schema* schema,Budget& budget){
    if(!schema||!container(schema->type)){
        auto value=scalar(v);
        if(schema)check_type(value,*schema);
        budget.add(value.s.size());return value;
    }
    auto* table=ccamr::as_table_object(v);
    if(!table)fail(EX1_TYPE,"expected Lua table");
    budget.add();Value out;out.type=schema->type;
    ccamr::Value key,next,item;
    if(out.type==EX1_LIST){
        auto n=table->table.raw_len();
        if(n>4096-budget.nodes)fail(EX1_LIMIT,"tree node budget exceeded");
        size_t count=0;
        while(table->table.next(key,next,item)){
            auto index=next.as_integer();
            if(!index||*index<1||static_cast<uint64_t>(*index)>n)fail(EX1_TYPE,"expected dense Lua list");
            ++count;key=next;
        }
        if(count!=n)fail(EX1_TYPE,"expected dense Lua list");
        for(size_t j=1;j<=n;++j)out.items.push_back(decode(table->table.raw_get_int(static_cast<int64_t>(j)),schema->item.get(),budget));
    }else{
        while(table->table.next(key,next,item)){
            auto name=next.as_string();if(!name)fail(EX1_TYPE,"expected string Lua map key");
            budget.key(name->size());out.keys.push_back(*name);
            out.items.push_back(decode(item,schema->item.get(),budget));key=next;
        }
    }
    return out;
}
ccamr::Value encode(ccamr::State& state,const Value& v){
    switch(v.type){
    case EX1_NIL:return {};
    case EX1_BOOL:return ccamr::Value(v.b);
    case EX1_I64:return ccamr::Value(v.i);
    case EX1_F64:return ccamr::Value(v.f);
    case EX1_STRING:return ccamr::Value(v.s);
    case EX1_LIST:case EX1_MAP:{
        auto* machine=ccamr::vm_current_machine(state);
        if(!machine)fail(EX1_NATIVE,"no attached Lua VM");
        ccamr::GcRoot root(machine->heap(),machine->heap().make_table());
        auto& table=ccamr::as_table_object(root.value())->table;
        for(size_t i=0;i<v.items.size();++i){
            auto item=encode(state,v.items[i]);
            if(v.type==EX1_LIST)table.raw_set_int(static_cast<int64_t>(i+1),std::move(item));
            else table.raw_set(ccamr::Value(v.keys[i]),std::move(item));
        }
        return root.value();
    }
    }fail(EX1_TYPE,"unsupported value");
}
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
