#include <yass/sdk.hpp>
#include <extens1bl.h>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
namespace {
struct Phase {
    yass::Job* job;
    void (yass::Job::*action)();
    bool completed=false;
};
void invoke(ex1_call* call,void* context,const ex1_value*,size_t argc){
    auto& p=*static_cast<Phase*>(context);
    try{
        if(argc||p.completed)throw std::runtime_error("invalid phase invocation");
        (p.job->*p.action)();
        p.completed=true;
        ex1_value v{};v.type=EX1_I64;v.as.i64=1;
        if(ex1_return(call,&v)!=EX1_OK)ex1_fail(call,"phase result rejected");
    }catch(const std::exception& e){ex1_fail(call,e.what());}
    catch(...){ex1_fail(call,"unknown native exception");}
}
}
int main(int argc,char** argv){
    if(argc!=4||std::string_view(argv[1])!="generate"){
        std::cerr<<"usage: yass generate INPUT.yass OUTPUT_DIR\n";return 2;
    }
    try{
        if(!ex1_available(EX1_TILLY))throw std::runtime_error("Extens1bl must be built with Tilly enabled");
        yass::Job job("generate",argv[2],argv[3]);
        Phase phases[]={{&job,&yass::Job::parse},{&job,&yass::Job::synthesize},{&job,&yass::Job::verify},{&job,&yass::Job::emit}};
        const char* names[]={"yass.parse","yass.synthesize","yass.verify","yass.emit"};
        std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> registry(ex1_registry_new(),ex1_registry_free);
        if(!registry)throw std::runtime_error("registry allocation failed");
        for(unsigned i=0;i<4;i++){
            ex1_function f{names[i],nullptr,0,EX1_I64,invoke,&phases[i]};
            if(ex1_register(registry.get(),&f)!=EX1_OK)throw std::runtime_error("cannot register phase");
        }
        ex1_session* raw=nullptr;
        if(ex1_open(registry.get(),EX1_TILLY,&raw)!=EX1_OK)throw std::runtime_error("cannot open Tilly");
        std::unique_ptr<ex1_session,decltype(&ex1_close)> session(raw,ex1_close);
        auto code=yass::read_text(yass::home()+"/tilly/Pipeline.tly",65536);
        const ex1_tree* value=nullptr;
        if(ex1_eval_tree(session.get(),code.data(),code.size(),"i64",&value)!=EX1_OK)
            throw std::runtime_error(ex1_error(session.get())?ex1_error(session.get()):"Tilly pipeline failed");
        for(auto& p:phases)if(!p.completed)throw std::runtime_error("Tilly pipeline did not complete");
        return 0;
    }catch(const std::exception& e){std::cerr<<"YASS: "<<e.what()<<"\n";return 1;}
}
