#include "internal.hpp"
#include <tcl.h>
namespace ex1 { namespace {
std::string_view bytes(Tcl_Obj* o){
    Tcl_Size n=0;const char* p=Tcl_GetStringFromObj(o,&n);
    if(!p||n<0)fail(EX1_NATIVE,"Xtl string conversion failed");
    return {p,static_cast<size_t>(n)};
}
Value decode(Tcl_Interp* ip,Tcl_Obj* o,ex1_type type){
    ex1_value w{};w.type=type;
    switch(type){
    case EX1_NIL:if(!bytes(o).empty())fail(EX1_TYPE,"nil requires empty Tcl string");break;
    case EX1_BOOL:if(Tcl_GetBooleanFromObj(ip,o,&w.as.boolean)!=TCL_OK)fail(EX1_TYPE,"expected Tcl Boolean");break;
    case EX1_I64:{Tcl_WideInt i=0;if(Tcl_GetWideIntFromObj(ip,o,&i)!=TCL_OK)fail(EX1_TYPE,"expected signed 64-bit Tcl integer");w.as.i64=static_cast<int64_t>(i);break;}
    case EX1_F64:if(Tcl_GetDoubleFromObj(ip,o,&w.as.f64)!=TCL_OK)fail(EX1_TYPE,"expected Tcl double");break;
    case EX1_STRING:return Value::text(bytes(o));
    }
    return Value::copy(w);
}
Tcl_Obj* encode(const Value& v){
    switch(v.type){
    case EX1_NIL:return Tcl_NewStringObj("",0);
    case EX1_BOOL:return Tcl_NewBooleanObj(v.b);
    case EX1_I64:return Tcl_NewWideIntObj(v.i);
    case EX1_F64:return Tcl_NewDoubleObj(v.f);
    case EX1_STRING:return Tcl_NewStringObj(v.s.data(),static_cast<Tcl_Size>(v.s.size()));
    }
    return nullptr;
}
int bridge(ClientData data,Tcl_Interp* ip,int n,Tcl_Obj*const* a){
    try{
        if(n<2)fail(EX1_TYPE,"usage: extens1bl name ?args...?");
        const auto& fn=lookup(*static_cast<const Registry*>(data),bytes(a[1]),static_cast<size_t>(n-2));
        std::vector<Value> args;args.reserve(n-2);
        for(int i=2;i<n;++i)args.push_back(decode(ip,a[i],fn.params[i-2]));
        Tcl_Obj* result=encode(invoke(fn,EX1_XTL,args));
        if(!result)fail(EX1_MEMORY,"Xtl allocation failed");
        Tcl_SetObjResult(ip,result);return TCL_OK;
    }catch(const std::exception& e){
        Tcl_SetObjResult(ip,Tcl_NewStringObj(e.what(),-1));return TCL_ERROR;
    }catch(...){
        Tcl_SetObjResult(ip,Tcl_NewStringObj("unknown extension error",-1));return TCL_ERROR;
    }
}
class Tcl final:public Backend{
    struct Delete {void operator()(Tcl_Interp* p)const{Tcl_DeleteInterp(p);}};
    std::unique_ptr<Tcl_Interp,Delete> ip;
public:
    explicit Tcl(const Registry& r):ip(Tcl_CreateInterp()){
        if(!ip)fail(EX1_MEMORY,"Xtl interpreter allocation failed");
        if(!Tcl_CreateObjCommand(ip.get(),"extens1bl",bridge,const_cast<Registry*>(&r),nullptr))
            fail(EX1_NATIVE,"Xtl registration failed");
    }
    Value eval(std::string_view text)override{
        auto rc=Tcl_EvalEx(ip.get(),text.data(),static_cast<Tcl_Size>(text.size()),0);
        auto result=bytes(Tcl_GetObjResult(ip.get()));
        if(rc!=TCL_OK)fail(EX1_SCRIPT,std::string(result));
        return Value::text(result);
    }
};
}
std::unique_ptr<Backend> make_xtl(const Registry& r){return std::make_unique<Tcl>(r);}
}
