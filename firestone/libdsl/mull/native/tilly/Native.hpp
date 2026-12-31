#pragma once
#include "../../../LibDSL.hpp"
#include <extens1bl.h>
#include <memory>
namespace mull::tilly {
namespace detail {
inline Value copy(const ex1_tree& tree) {
    const auto& v=tree.value;
    switch(v.type) {
    case EX1_NIL:return {};
    case EX1_BOOL:return Value(v.as.boolean!=0);
    case EX1_I64:{
        double n=static_cast<double>(v.as.i64);
        if(n>=0x1p63||static_cast<int64_t>(n)!=v.as.i64)throw Error("Tilly i64 does not fit MuLL binary64 exactly");
        return Value(n);
    }
    case EX1_F64:return Value(v.as.f64);
    case EX1_STRING:return Value(std::string(v.as.string.data?v.as.string.data:"",v.as.string.size));
    case EX1_LIST:{Value::List list;for(size_t i=0;i<tree.count;++i)list.push_back(copy(tree.items[i]));return Value(std::move(list));}
    case EX1_MAP:{Value::Object map;for(size_t i=0;i<tree.count;++i)map.emplace(std::string(tree.keys[i].data,tree.keys[i].size),copy(tree.items[i]));return Value(std::move(map));}
    }
    throw Error("unsupported Tilly result");
}
struct Session {
    ex1_session* session=nullptr;
    ~Session(){ex1_close(session);}
};
}
// Snapshot an optional host registry, then expose Tilly:Eval(source,schema).
// Registry user data must remain alive as long as the MuLL runtime. No VM
// state or library handles are shared with the Tilly backend.
inline void install(Runtime& vm,const ex1_registry* registry=nullptr) {
    auto state=std::make_shared<detail::Session>();
    // Open lazily for default CLI installations so builds against an
    // Extens1bl without Tilly still run ordinary MuLL programs.
    if(registry) {
        auto status=ex1_open(registry,EX1_TILLY,&state->session);
        if(status!=EX1_OK)throw Error(std::string("cannot open Tilly: ")+ex1_status_name(status));
    }
    Value::Object package;
    package.emplace("Available",Value(Value::Native([](const auto& args){arity(args,0);return Value(ex1_available(EX1_TILLY)!=0);})));
    package.emplace("Eval",Value(Value::Native([state](const auto& args){
        arity(args,2);const auto& source=args[0].string();const auto& schema=args[1].string();
        if(schema.find('\0')!=schema.npos)throw Error("NUL in Tilly result schema");
        if(!state->session){
            std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> empty(ex1_registry_new(),ex1_registry_free);
            if(!empty)throw Error("cannot create Tilly registry");
            auto status=ex1_open(empty.get(),EX1_TILLY,&state->session);
            if(status!=EX1_OK)throw Error(std::string("cannot open Tilly: ")+ex1_status_name(status));
        }
        const ex1_tree* result=nullptr;
        auto status=ex1_eval_tree(state->session,source.data(),source.size(),schema.c_str(),&result);
        if(status!=EX1_OK)throw Error(std::string("Tilly: ")+ex1_error(state->session));
        if(!result)throw Error("missing Tilly result");
        return detail::copy(*result);
    })));
    vm.define("Tilly",Value(std::move(package)));
}
}
