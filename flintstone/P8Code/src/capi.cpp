#include <p8code/p8code.h>
#include <p8code/p8code.hpp>
#include <cstring>
#include <memory>
struct p8code_module { p8code::Module module; };
namespace {
void diag(char* dst,size_t n,const char* msg) noexcept {
    if(dst&&n){auto len=std::min(n-1,std::strlen(msg));std::memcpy(dst,msg,len);dst[len]=0;}
}
template<class F> p8code_status guarded(char* err,size_t n,p8code_status on_error,F f) noexcept {
    diag(err,n,"");
    try{return f();}
    catch(const p8code::Error& e){diag(err,n,e.what());return on_error;}
    catch(const std::exception& e){diag(err,n,e.what());return P8CODE_INTERNAL;}
    catch(...){diag(err,n,"unknown C++ failure");return P8CODE_INTERNAL;}
}
}
extern "C" {
p8code_status p8code_load(const uint8_t* data,size_t n,p8code_module** out,char* err,size_t len) {
    if(out)*out=nullptr;
    return guarded(err,len,P8CODE_INVALID,[&]{
        p8code::require(data&&out,"null load argument");
        auto m=std::make_unique<p8code_module>();m->module=p8code::load_verified({data,n});
        *out=m.release();return P8CODE_OK;
    });
}
p8code_status p8code_assemble(const char* data,size_t n,p8code_module** out,char* err,size_t len) {
    if(out)*out=nullptr;
    return guarded(err,len,P8CODE_INVALID,[&]{
        p8code::require(data&&out,"null assemble argument");
        auto m=std::make_unique<p8code_module>();m->module=p8code::assemble({data,n});
        p8code::verify(m->module);*out=m.release();return P8CODE_OK;
    });
}
void p8code_destroy(p8code_module* m){delete m;}
p8code_status p8code_encode(const p8code_module* m,uint8_t* data,size_t* n,char* err,size_t len){
    return guarded(err,len,P8CODE_INVALID,[&]{
        p8code::require(m&&n,"null encode argument");auto bytes=p8code::encode(m->module);
        auto cap=*n;*n=bytes.size();if(!data)return P8CODE_OK;if(cap<bytes.size())return P8CODE_BUFFER;
        std::memcpy(data,bytes.data(),bytes.size());return P8CODE_OK;
    });
}
p8code_status p8code_run(const p8code_module* m,const uint64_t* args,size_t argc,
                        uint64_t* results,size_t* n,uint64_t fuel,uint64_t* steps,char* err,size_t len) {
    if(steps)*steps=0;
    return guarded(err,len,P8CODE_INVALID,[&]{
        using namespace p8code;
        require(m&&n&&(args||!argc),"null run argument");
        const auto& mod=m->module;const auto& sig=mod.signatures[mod.functions[mod.entry].signature];
        require(argc==sig.params.size(),"argument count mismatch");
        for(size_t i=0;i<argc;++i){const auto& t=mod.types[sig.params[i]];require(scalar(t)&&!(args[i]&~mask(t.arg)),"noncanonical scalar argument");}
        for(auto t:sig.results)require(scalar(mod.types[t]),"non-scalar result not supported by C ABI");
        const auto cap=*n;*n=sig.results.size();
        if(cap<*n||(!results&&*n))return P8CODE_BUFFER;
        std::vector<Word> v;if(argc)v.assign(args,args+argc);
        try {
            auto result=Interpreter(mod,Limits{fuel}).run(v);
            for(size_t i=0;i<result.results.size();++i)results[i]=result.results[i].bits;
            if(steps)*steps=result.steps;
            return P8CODE_OK;
        }catch(const Error& e){diag(err,len,e.what());return P8CODE_TRAP;}
    });
}
}
