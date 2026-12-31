#include "internal.hpp"
#include <lazuli/lazuli.hpp>
namespace ex1 { namespace {
Value scalar(const lazuli::Value& v){
    ex1_value w{};
    if(v.is_nil())w.type=EX1_NIL;
    else if(v.is_bool()){w.type=EX1_BOOL;w.as.boolean=v.as_bool();}
    else if(v.is_int()){w.type=EX1_I64;try{w.as.i64=v.as_int();}catch(const lazuli::Error&){fail(EX1_TYPE,"integer out of int64 range");}}
    else if(v.is_float()){w.type=EX1_F64;w.as.f64=v.as_double();}
    else if(v.is_string()){w.type=EX1_STRING;auto& s=v.as_string();w.as.string={s.data(),s.size()};}
    else fail(EX1_TYPE,"unsupported Lazuli value");
    return Value::copy(w);
}
Value decode(const lazuli::Value& v,const Schema* schema,Budget& budget){
    if(!schema||!container(schema->type)){
        auto value=scalar(v);if(schema)check_type(value,*schema);
        budget.add(value.s.size());return value;
    }
    budget.add();Value out;out.type=schema->type;
    if(out.type==EX1_LIST){
        if(!v.is_array())fail(EX1_TYPE,"expected Ruby Array");
        auto& a=v.array_items();
        if(a.size()>4096-budget.nodes)fail(EX1_LIMIT,"tree node budget exceeded");
        for(const auto& item:a)out.items.push_back(decode(item,schema->item.get(),budget));
    }else{
        if(!v.is_hash())fail(EX1_TYPE,"expected Ruby Hash");
        auto& a=v.hash_items();
        if(a.size()>4096-budget.nodes)fail(EX1_LIMIT,"tree node budget exceeded");
        std::set<std::string> seen;
        for(const auto& item:a){
            if(!item.first.is_string())fail(EX1_TYPE,"expected String Ruby map key");
            auto& key=item.first.as_string();budget.key(key.size());
            if(!seen.insert(key).second)fail(EX1_TYPE,"duplicate map key");
            out.keys.push_back(key);out.items.push_back(decode(item.second,schema->item.get(),budget));
        }
    }
    return out;
}
lazuli::Value encode(const Value& v){
    switch(v.type){
    case EX1_NIL:return {};
    case EX1_BOOL:return lazuli::Value::boolean(v.b);
    case EX1_I64:return lazuli::Value::integer(v.i);
    case EX1_F64:return lazuli::Value::floating(v.f);
    case EX1_STRING:return lazuli::Value::string(v.s);
    case EX1_LIST:{
        lazuli::Value::Array a;for(const auto& item:v.items)a.push_back(encode(item));
        return lazuli::Value::array(std::move(a));
    }
    case EX1_MAP:{
        lazuli::Value::Hash h;for(size_t i=0;i<v.items.size();++i)h.emplace_back(lazuli::Value::string(v.keys[i]),encode(v.items[i]));
        return lazuli::Value::hash(std::move(h));
    }
    }fail(EX1_TYPE,"unsupported value");
}
class Ruby final:public Backend{
    std::unique_ptr<lazuli::Interpreter> engine;
public:
    explicit Ruby(const Registry& r){
        auto registry=lazuli::make_registry();
        registry.global("extens1bl",[&r](auto&,const auto&,const auto& a,const auto& block){
            try{
                if(!block.is_nil())fail(EX1_TYPE,"extension does not accept a Ruby block");
                if(a.empty()||!a[0].is_string())fail(EX1_TYPE,"extension name must be a string");
                const auto& fn=lookup(r,a[0].as_string(),a.size()-1);
                std::vector<Value> args;args.reserve(a.size()-1);
                Budget budget;
                for(size_t i=1;i<a.size();++i)args.push_back(decode(a[i],&fn.params[i-1],budget));
                return encode(invoke(fn,EX1_LAZULI,args));
            }catch(const std::exception& e){throw lazuli::Error(e.what(),"RuntimeError");}
        });
        registry.global("extens1bl_signature",[&r](auto&,const auto&,const auto& a,const auto& block){
            try{
                if(a.size()!=1||!a[0].is_string()||!block.is_nil())fail(EX1_TYPE,"expected extension name");
                return encode(signature(r,a[0].as_string()));
            }catch(const std::exception& e){throw lazuli::Error(e.what(),"RuntimeError");}
        });
        registry.global("extens1bl_list",[&r](auto&,const auto&,const auto& a,const auto& block){
            try{
                if(!a.empty()||!block.is_nil())fail(EX1_TYPE,"catalogue takes no arguments");
                return encode(catalogue(r));
            }catch(const std::exception& e){throw lazuli::Error(e.what(),"RuntimeError");}
        });
        engine=std::make_unique<lazuli::Interpreter>(std::move(registry));
    }
    Value eval(std::string_view text,const Schema* schema)override{
        lazuli::Value result;
        try{result=engine->eval(text);}
        catch(const std::exception& e){fail(EX1_SCRIPT,e.what());}
        Budget budget;return decode(result,schema,budget);
    }
};
}
std::unique_ptr<Backend> make_lazuli(const Registry& r){return std::make_unique<Ruby>(r);}
}
