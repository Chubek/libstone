#include "internal.hpp"
#include <tcl.h>
namespace ex1 { namespace {
std::string_view bytes(Tcl_Obj* o){
    Tcl_Size n=0;const char* p=Tcl_GetStringFromObj(o,&n);
    if(!p||n<0)fail(EX1_NATIVE,"Xtl string conversion failed");
    return {p,static_cast<size_t>(n)};
}
Value scalar(Tcl_Interp* ip,Tcl_Obj* o,ex1_type type){
    ex1_value w{};w.type=type;
    switch(type){
    case EX1_NIL:if(!bytes(o).empty())fail(EX1_TYPE,"nil requires empty Tcl string");break;
    case EX1_BOOL:if(Tcl_GetBooleanFromObj(ip,o,&w.as.boolean)!=TCL_OK)fail(EX1_TYPE,"expected Tcl Boolean");break;
    case EX1_I64:{Tcl_WideInt i=0;if(Tcl_GetWideIntFromObj(ip,o,&i)!=TCL_OK)fail(EX1_TYPE,"expected signed 64-bit Tcl integer");w.as.i64=static_cast<int64_t>(i);break;}
    case EX1_F64:if(Tcl_GetDoubleFromObj(ip,o,&w.as.f64)!=TCL_OK)fail(EX1_TYPE,"expected Tcl double");break;
    case EX1_STRING:return Value::text(bytes(o));
    default:fail(EX1_TYPE,"invalid scalar schema");
    }
    return Value::copy(w);
}
Value decode(Tcl_Interp* ip,Tcl_Obj* o,const Schema& schema,Budget& budget){
    if(!container(schema.type)){
        auto value=scalar(ip,o,schema.type);budget.add(value.s.size());return value;
    }
    budget.add();Value out;out.type=schema.type;
    Tcl_Size n=0;Tcl_Obj** items=nullptr;
    if(Tcl_ListObjGetElements(ip,o,&n,&items)!=TCL_OK||n<0)fail(EX1_TYPE,"expected Tcl list/dict");
    if(out.type==EX1_MAP&&n%2)fail(EX1_TYPE,"expected Tcl key/value pairs");
    size_t count=static_cast<size_t>(n)/(out.type==EX1_MAP?2:1);
    if(count>4096-budget.nodes)fail(EX1_LIMIT,"tree node budget exceeded");
    std::set<std::string> seen;
    for(size_t i=0;i<count;++i){
        if(out.type==EX1_MAP){
            auto k=bytes(items[2*i]);budget.key(k.size());std::string key(k);
            if(!seen.insert(key).second)fail(EX1_TYPE,"duplicate map key");
            out.keys.push_back(std::move(key));
        }
        out.items.push_back(decode(ip,items[out.type==EX1_MAP?2*i+1:i],*schema.item,budget));
    }
    return out;
}
struct Release {void operator()(Tcl_Obj* obj)const{Tcl_DecrRefCount(obj);}};
using Obj=std::unique_ptr<Tcl_Obj,Release>;
Obj own(Tcl_Obj* o){if(!o)fail(EX1_MEMORY,"Xtl allocation failed");Tcl_IncrRefCount(o);return Obj(o);}
Obj encode(Tcl_Interp* ip,const Value& v){
    switch(v.type){
    case EX1_NIL:return own(Tcl_NewStringObj("",0));
    case EX1_BOOL:return own(Tcl_NewBooleanObj(v.b));
    case EX1_I64:return own(Tcl_NewWideIntObj(v.i));
    case EX1_F64:return own(Tcl_NewDoubleObj(v.f));
    case EX1_STRING:return own(Tcl_NewStringObj(v.s.data(),static_cast<Tcl_Size>(v.s.size())));
    case EX1_LIST:case EX1_MAP:{
        auto result=own(v.type==EX1_LIST?Tcl_NewListObj(0,nullptr):Tcl_NewDictObj());
        for(size_t i=0;i<v.items.size();++i){
            auto item=encode(ip,v.items[i]);
            int rc;
            if(v.type==EX1_LIST)rc=Tcl_ListObjAppendElement(ip,result.get(),item.get());
            else{
                auto k=own(Tcl_NewStringObj(v.keys[i].data(),static_cast<Tcl_Size>(v.keys[i].size())));
                rc=Tcl_DictObjPut(ip,result.get(),k.get(),item.get());
            }
            if(rc!=TCL_OK)fail(EX1_NATIVE,"Xtl container construction failed");
        }
        return result;
    }
    }fail(EX1_TYPE,"invalid result");
}
int bridge(ClientData data,Tcl_Interp* ip,int n,Tcl_Obj*const* a){
    try{
        if(n<2)fail(EX1_TYPE,"usage: extens1bl name ?args...?");
        const auto& fn=lookup(*static_cast<const Registry*>(data),bytes(a[1]),static_cast<size_t>(n-2));
        std::vector<Value> args;args.reserve(n-2);
        Budget budget;
        for(int i=2;i<n;++i)args.push_back(decode(ip,a[i],fn.params[i-2],budget));
        auto result=encode(ip,invoke(fn,EX1_XTL,args));
        Tcl_SetObjResult(ip,result.get());return TCL_OK;
    }catch(const std::exception& e){
        Tcl_SetObjResult(ip,Tcl_NewStringObj(e.what(),-1));return TCL_ERROR;
    }catch(...){
        Tcl_SetObjResult(ip,Tcl_NewStringObj("unknown extension error",-1));return TCL_ERROR;
    }
}
int describe_tcl(ClientData data,Tcl_Interp* ip,int n,Tcl_Obj*const* a){
    try{
        if(n!=2)fail(EX1_TYPE,"expected extension name");
        auto result=encode(ip,signature(*static_cast<const Registry*>(data),bytes(a[1])));
        Tcl_SetObjResult(ip,result.get());return TCL_OK;
    }catch(const std::exception& e){
        Tcl_SetObjResult(ip,Tcl_NewStringObj(e.what(),-1));return TCL_ERROR;
    }catch(...){return TCL_ERROR;}
}
int list_tcl(ClientData data,Tcl_Interp* ip,int n,Tcl_Obj*const*){
    try{
        if(n!=1)fail(EX1_TYPE,"catalogue takes no arguments");
        auto result=encode(ip,catalogue(*static_cast<const Registry*>(data)));
        Tcl_SetObjResult(ip,result.get());return TCL_OK;
    }catch(const std::exception& e){
        Tcl_SetObjResult(ip,Tcl_NewStringObj(e.what(),-1));return TCL_ERROR;
    }catch(...){return TCL_ERROR;}
}
class Tcl final:public Backend{
    struct Delete {void operator()(Tcl_Interp* p)const{Tcl_DeleteInterp(p);}};
    std::unique_ptr<Tcl_Interp,Delete> ip;
public:
    explicit Tcl(const Registry& r):ip(Tcl_CreateInterp()){
        if(!ip)fail(EX1_MEMORY,"Xtl interpreter allocation failed");
        if(!Tcl_CreateObjCommand(ip.get(),"extens1bl",bridge,const_cast<Registry*>(&r),nullptr)||
           !Tcl_CreateObjCommand(ip.get(),"extens1bl_signature",describe_tcl,const_cast<Registry*>(&r),nullptr)||
           !Tcl_CreateObjCommand(ip.get(),"extens1bl_list",list_tcl,const_cast<Registry*>(&r),nullptr))
            fail(EX1_NATIVE,"Xtl registration failed");
    }
    Value eval(std::string_view text,const Schema* schema)override{
        auto rc=Tcl_EvalEx(ip.get(),text.data(),static_cast<Tcl_Size>(text.size()),0);
        if(rc!=TCL_OK)fail(EX1_SCRIPT,std::string(bytes(Tcl_GetObjResult(ip.get()))));
        if(!schema)return Value::text(bytes(Tcl_GetObjResult(ip.get())));
        Budget budget;return decode(ip.get(),Tcl_GetObjResult(ip.get()),*schema,budget);
    }
};
}
std::unique_ptr<Backend> make_xtl(const Registry& r){return std::make_unique<Tcl>(r);}
}
