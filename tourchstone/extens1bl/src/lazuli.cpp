#include "internal.hpp"
#include <lazuli/lazuli.hpp>
namespace ex1 { namespace {
Value decode(const lazuli::Value& v){
    ex1_value w{};
    if(v.is_nil())w.type=EX1_NIL;
    else if(v.is_bool()){w.type=EX1_BOOL;w.as.boolean=v.as_bool();}
    else if(v.is_int()){w.type=EX1_I64;try{w.as.i64=v.as_int();}catch(const lazuli::Error&){fail(EX1_TYPE,"integer out of int64 range");}}
    else if(v.is_float()){w.type=EX1_F64;w.as.f64=v.as_double();}
    else if(v.is_string()){w.type=EX1_STRING;auto& s=v.as_string();w.as.string={s.data(),s.size()};}
    else fail(EX1_TYPE,"unsupported Lazuli value");
    return Value::copy(w);
}
lazuli::Value encode(const Value& v){
    switch(v.type){
    case EX1_NIL:return {};
    case EX1_BOOL:return lazuli::Value::boolean(v.b);
    case EX1_I64:return lazuli::Value::integer(v.i);
    case EX1_F64:return lazuli::Value::floating(v.f);
    case EX1_STRING:return lazuli::Value::string(v.s);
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
                for(size_t i=1;i<a.size();++i)args.push_back(decode(a[i]));
                return encode(invoke(fn,EX1_LAZULI,args));
            }catch(const std::exception& e){throw lazuli::Error(e.what(),"RuntimeError");}
        });
        engine=std::make_unique<lazuli::Interpreter>(std::move(registry));
    }
    Value eval(std::string_view text)override{
        lazuli::Value result;
        try{result=engine->eval(text);}
        catch(const std::exception& e){fail(EX1_SCRIPT,e.what());}
        return decode(result);
    }
};
}
std::unique_ptr<Backend> make_lazuli(const Registry& r){return std::make_unique<Ruby>(r);}
}
