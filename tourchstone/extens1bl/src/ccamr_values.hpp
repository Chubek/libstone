#pragma once
#include "internal.hpp"
#include <ccamr/vm.hpp>
namespace ex1::ccamr_values {
inline Value scalar(const ccamr::Value& v){
    ex1_value w{};
    if(v.is_nil())w.type=EX1_NIL;
    else if(auto p=v.as_boolean()){w.type=EX1_BOOL;w.as.boolean=*p;}
    else if(auto p=v.as_integer()){w.type=EX1_I64;w.as.i64=*p;}
    else if(auto p=v.as_float()){w.type=EX1_F64;w.as.f64=*p;}
    else if(auto p=v.as_string()){w.type=EX1_STRING;w.as.string={p->data(),p->size()};}
    else fail(EX1_TYPE,"unsupported CCAMR value");
    return Value::copy(w);
}
inline Value decode(const ccamr::Value& v,const Schema* schema,Budget& budget){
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
inline ccamr::Value encode(ccamr::State& state,const Value& v){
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
}
