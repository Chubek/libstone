#include "internal.hpp"
#include <cstring>
struct ex1_registry { ex1::Registry functions; std::string error; };
struct ex1_call {
    ex1_language language;
    ex1_type expected;
    ex1::Value result;
    ex1_status status=EX1_NATIVE;
    std::string error="native callback did not return";
    bool completed=false;
};
struct ex1_session {
    ex1::Registry functions;
    std::unique_ptr<ex1::Backend> backend;
    ex1::Value result;
    std::string error;
    bool busy=false;
};
namespace {
void error_text(std::string& out,const char* msg) noexcept {
    try{out.assign(msg?msg:"unknown error");}catch(...){out.clear();}
}
template<class F> ex1_status guard(std::string& error,F&& f) noexcept{
    try{error.clear();f();return EX1_OK;}
    catch(const ex1::Failure& e){error_text(error,e.what());return e.status;}
    catch(const std::bad_alloc&){error_text(error,"allocation failed");return EX1_MEMORY;}
    catch(const std::exception& e){error_text(error,e.what());return EX1_NATIVE;}
    catch(...){error_text(error,"unknown native exception");return EX1_NATIVE;}
}
bool valid_name(std::string_view n){
    if(n.empty()||n.size()>ex1::max_name)return false;
    bool first=true;
    for(char c:n){
        if(c=='.'){if(first)return false;first=true;continue;}
        bool letter=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';
        if(!letter&&(first||c<'0'||c>'9'))return false;
        first=false;
    }
    return !first;
}
}
namespace ex1 {
const Function& lookup(const Registry& r,std::string_view name,size_t count){
    auto it=r.find(name);
    if(it==r.end())fail(EX1_INVALID,"unknown extension function");
    if(count!=it->second.params.size())fail(EX1_TYPE,"wrong number of arguments");
    return it->second;
}
Value invoke(const Function& fn,ex1_language lang,const std::vector<Value>& args){
    if(args.size()!=fn.params.size())fail(EX1_TYPE,"wrong number of arguments");
    std::vector<ex1_value> wire;wire.reserve(args.size());
    for(size_t j=0;j<args.size();++j){
        if(args[j].type!=fn.params[j])fail(EX1_TYPE,"argument type mismatch");
        wire.push_back(args[j].view());
    }
    ex1_call call{lang,fn.result,{},EX1_NATIVE,"native callback did not return",false};
    try{fn.callback(&call,fn.user,wire.data(),wire.size());}
    catch(const std::exception& e){fail(EX1_NATIVE,e.what());}
    catch(...){fail(EX1_NATIVE,"native exception");}
    if(call.status!=EX1_OK)fail(call.status,call.error);
    return std::move(call.result);
}
}
extern "C" {
unsigned ex1_abi_version(void){return EXTENS1BL_ABI_VERSION;}
const char* ex1_status_name(ex1_status s){
    switch(s){case EX1_OK:return "ok";case EX1_INVALID:return "invalid";case EX1_DUPLICATE:return "duplicate";
    case EX1_TYPE:return "type";case EX1_SCRIPT:return "script";case EX1_NATIVE:return "native";
    case EX1_LIMIT:return "limit";case EX1_MEMORY:return "memory";case EX1_BUSY:return "busy";
    case EX1_UNAVAILABLE:return "unavailable";} return "unknown";
}
ex1_registry* ex1_registry_new(void){try{return new ex1_registry;}catch(...){return nullptr;}}
void ex1_registry_free(ex1_registry* r){delete r;}
const char* ex1_registry_error(const ex1_registry* r){return r?r->error.c_str():"null registry";}
ex1_status ex1_register(ex1_registry* r,const ex1_function* f){
    if(!r)return EX1_INVALID;
    return guard(r->error,[&]{
        if(!f||!f->name||!f->callback||(!f->params&&f->argc)||!ex1::valid_type(f->result))
            ex1::fail(EX1_INVALID,"invalid function descriptor");
        if(f->argc>ex1::max_args||r->functions.size()>=ex1::max_functions)
            ex1::fail(EX1_LIMIT,"registration limit exceeded");
        if(!valid_name(f->name))ex1::fail(EX1_INVALID,"invalid function name");
        ex1::Function fn{{},f->result,f->callback,f->user};
        for(size_t i=0;i<f->argc;++i){
            if(!ex1::valid_type(f->params[i]))ex1::fail(EX1_TYPE,"invalid parameter type");
            fn.params.push_back(f->params[i]);
        }
        if(!r->functions.emplace(f->name,std::move(fn)).second)ex1::fail(EX1_DUPLICATE,"duplicate extension function");
    });
}
int ex1_available(ex1_language lang){
    switch(lang){
#ifdef EX1_CCAMR_ENABLED
    case EX1_CCAMR:return 1;
#endif
#ifdef EX1_LAZULI_ENABLED
    case EX1_LAZULI:return 1;
#endif
#ifdef EX1_XTL_ENABLED
    case EX1_XTL:return 1;
#endif
    default:return 0;}
}
ex1_status ex1_open(const ex1_registry* r,ex1_language lang,ex1_session** out){
    if(!out)return EX1_INVALID;
    *out=nullptr;
    if(!r||lang<EX1_CCAMR||lang>EX1_XTL)return EX1_INVALID;
    if(!ex1_available(lang))return EX1_UNAVAILABLE;
    std::string error;
    return guard(error,[&]{
        auto s=std::make_unique<ex1_session>();s->functions=r->functions;
        switch(lang){
#ifdef EX1_CCAMR_ENABLED
        case EX1_CCAMR:s->backend=ex1::make_ccamr(s->functions);break;
#endif
#ifdef EX1_LAZULI_ENABLED
        case EX1_LAZULI:s->backend=ex1::make_lazuli(s->functions);break;
#endif
#ifdef EX1_XTL_ENABLED
        case EX1_XTL:s->backend=ex1::make_xtl(s->functions);break;
#endif
        default:ex1::fail(EX1_UNAVAILABLE,"backend unavailable");
        }
        *out=s.release();
    });
}
void ex1_close(ex1_session* s){if(s&&!s->busy)delete s;}
ex1_language ex1_call_language(const ex1_call* c){return c?c->language:(ex1_language)0;}
ex1_status ex1_return(ex1_call* c,const ex1_value* v){
    if(!c||!v)return EX1_INVALID;
    if(c->completed)return EX1_INVALID;
    c->completed=true;
    c->status=guard(c->error,[&]{
        if(v->type!=c->expected)ex1::fail(EX1_TYPE,"wrong native result type");
        c->result=ex1::Value::copy(*v);
    });
    return c->status;
}
ex1_status ex1_fail(ex1_call* c,const char* msg){
    if(!c||c->completed)return EX1_INVALID;
    c->completed=true;c->status=EX1_NATIVE;error_text(c->error,msg);return c->status;
}
const char* ex1_error(const ex1_session* s){return s?s->error.c_str():"null session";}
ex1_status ex1_eval(ex1_session* s,const char* src,size_t len,ex1_value* out){
    if(!s||!out||(!src&&len))return EX1_INVALID;
    *out={};
    if(s->busy)return EX1_BUSY;
    struct Busy{bool& b;explicit Busy(bool& v):b(v){b=true;}~Busy(){b=false;}} busy(s->busy);
    return guard(s->error,[&]{
        if(len>ex1::max_bytes)ex1::fail(EX1_LIMIT,"source limit exceeded");
        if(len&&std::memchr(src,0,len))ex1::fail(EX1_INVALID,"NUL in script source");
        s->result=s->backend->eval({src?src:"",len});*out=s->result.view();
    });
}
}
