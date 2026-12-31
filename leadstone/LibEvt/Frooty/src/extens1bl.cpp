#include <libevt/frooty_extens1bl.hpp>
#include <extens1bl.h>
#include <limits>
#include <memory>
#include <stdexcept>
namespace libevt::frooty {
namespace {
ex1_language lang(ScriptLanguage l){
    switch(l){case ScriptLanguage::ccamr:return EX1_CCAMR;case ScriptLanguage::lazuli:return EX1_LAZULI;case ScriptLanguage::xtl:return EX1_XTL;}
    throw std::invalid_argument("invalid Frooty script language");
}
struct Context {
    const Event& event;
    uint64_t observed;
    size_t calls=0,bytes=0;
    bool failed=false;
    std::vector<std::string> messages;
};
void check(ex1_status s,const char* op,const char* detail=nullptr){
    if(s!=EX1_OK)throw std::runtime_error(std::string("Frooty script ")+op+": "+ex1_status_name(s)+(detail?std::string(": ")+detail:""));
}
template<class F> void callback(ex1_call* call,void* ptr,F&& fn)noexcept{
    auto& c=*static_cast<Context*>(ptr);
    try{
        if(c.failed||++c.calls>1024)throw std::runtime_error("Frooty callback budget exceeded");
        if(fn(c)!=EX1_OK)c.failed=true;
    }catch(const std::exception& e){c.failed=true;ex1_fail(call,e.what());}
    catch(...){c.failed=true;ex1_fail(call,"unknown Frooty callback error");}
}
ex1_value string_value(std::string_view s){ex1_value v{};v.type=EX1_STRING;v.as.string={s.data(),s.size()};return v;}
ex1_value integer_value(uint64_t n){
    if(n>static_cast<uint64_t>(INT64_MAX))throw std::runtime_error("event clock overflow");
    ex1_value v{};v.type=EX1_I64;v.as.i64=static_cast<int64_t>(n);return v;
}
void timer(ex1_call* call,void* ptr,const ex1_value*,size_t){
    callback(call,ptr,[&](Context& c){auto v=string_value(c.event.timer);return ex1_return(call,&v);});
}
void payload(ex1_call* call,void* ptr,const ex1_value*,size_t){
    callback(call,ptr,[&](Context& c){auto v=string_value(c.event.payload);return ex1_return(call,&v);});
}
void scheduled(ex1_call* call,void* ptr,const ex1_value*,size_t){
    callback(call,ptr,[&](Context& c){auto v=integer_value(c.event.time);return ex1_return(call,&v);});
}
void observed(ex1_call* call,void* ptr,const ex1_value*,size_t){
    callback(call,ptr,[&](Context& c){auto v=integer_value(c.observed);return ex1_return(call,&v);});
}
void publish_cb(ex1_call* call,void* ptr,const ex1_value* a,size_t n){
    callback(call,ptr,[&](Context& c){
        if(n!=1||a[0].type!=EX1_STRING||a[0].as.string.size>1048576-c.bytes)
            throw std::runtime_error("Frooty publication limit");
        c.bytes+=a[0].as.string.size;
        c.messages.emplace_back(a[0].as.string.data?a[0].as.string.data:"",a[0].as.string.size);
        ex1_value v{};v.type=EX1_BOOL;v.as.boolean=1;return ex1_return(call,&v);
    });
}
}
bool script_available(ScriptLanguage l)noexcept{try{return ex1_available(lang(l))!=0;}catch(...){return false;}}
Handler script_handler(ScriptLanguage l,std::string source,Publish publish){
    auto selected=lang(l);
    if(!script_available(l)||source.empty()||source.size()>1048576||source.find('\0')!=source.npos||!publish)
        throw std::invalid_argument("unavailable interpreter or invalid Frooty script");
    return [selected,source=std::move(source),publish=std::move(publish)](const Event& event,uint64_t time){
        Context c{event,time,0,0,false,{}};
        std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> reg(ex1_registry_new(),ex1_registry_free);
        if(!reg)throw std::bad_alloc();
        static constexpr ex1_type text=EX1_STRING;
        ex1_function functions[]={
            {"frooty.timer",nullptr,0,EX1_STRING,timer,&c},
            {"frooty.payload",nullptr,0,EX1_STRING,payload,&c},
            {"frooty.scheduled",nullptr,0,EX1_I64,scheduled,&c},
            {"frooty.observed",nullptr,0,EX1_I64,observed,&c},
            {"frooty.publish",&text,1,EX1_BOOL,publish_cb,&c}
        };
        for(auto& f:functions){auto r=ex1_register(reg.get(),&f);check(r,"register",ex1_registry_error(reg.get()));}
        ex1_session* raw=nullptr;check(ex1_open(reg.get(),selected,&raw),"open");
        std::unique_ptr<ex1_session,decltype(&ex1_close)> session(raw,ex1_close);
        ex1_value result{};auto status=ex1_eval(session.get(),source.data(),source.size(),&result);
        check(status,"evaluate",ex1_error(session.get()));
        if(c.failed)throw std::runtime_error("Frooty script callback failed");
        for(const auto& message:c.messages)publish(event,message);
    };
}
}
