#include <machina/machina.h>
#include <machina/machina.hpp>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
using namespace machina;
struct machina_project { Project project; };
struct Image { Machine m; Program p; Policy policy; };
struct machina_program { std::shared_ptr<const Image> image; };
struct machina_execution {
    std::shared_ptr<const Image> image;Runtime runtime;std::unique_ptr<Jit> baseline,optimized;
    explicit machina_execution(std::shared_ptr<const Image> x):image(std::move(x)),runtime(image->m){}
};
namespace{
thread_local std::string err;
template<class T,class F> T protect(T invalid,F f) noexcept {
    try{err.clear();return f();}
    catch(const std::exception& e){try{err=e.what();}catch(...){}}
    catch(...){try{err="unknown failure";}catch(...){}}
    return invalid;
}
template<class T> T& must(T* p){if(!p)throw Diagnostic("null handle or argument");return *p;}
const char* str(const char* x){must(x);return x;}
machina_program* image(machina_project* h,Program p){
    auto& x=must(h).project;
    return new machina_program{std::make_shared<Image>(Image{x.machine,std::move(p),x.policy})};
}
}
extern "C" {
unsigned machina_abi_version(void){return MACHINA_ABI_VERSION;}
const char *machina_last_error(void){return err.c_str();}
machina_project* machina_project_open(const char* path){return protect<machina_project*>(nullptr,[&]{return new machina_project{Project::load(str(path))};});}
void machina_project_close(machina_project* p){delete p;}
machina_program* machina_compile(machina_project* p,const char* s){return protect<machina_program*>(nullptr,[&]{return image(p,must(p).project.compile(str(s)));});}
machina_program* machina_assemble(machina_project* p,const char* s){return protect<machina_program*>(nullptr,[&]{return image(p,assemble(must(p).project.machine,str(s)));});}
machina_program* machina_program_load(machina_project* p,const char* s){return protect<machina_program*>(nullptr,[&]{return image(p,load_bytecode(must(p).project.machine,str(s)));});}
int machina_program_save(const machina_program* p,const char* s){return protect(-1,[&]{auto& x=*must(p).image;save_bytecode(x.m,x.p,str(s));return 0;});}
void machina_program_free(machina_program* p){delete p;}
machina_execution* machina_execution_new(const machina_program* p){return protect<machina_execution*>(nullptr,[&]{return new machina_execution(must(p).image);});}
void machina_execution_free(machina_execution* e){delete e;}
int machina_execution_run(machina_execution* e,machina_tier tier,uint64_t fuel){
    return protect(-1,[&]{
        auto& x=must(e);
        const auto& i=*x.image;
        // A C caller can pass any value of the enum's underlying integer type.
        std::underlying_type_t<machina_tier> value;
        std::memcpy(&value,&tier,sizeof value);
        if(static_cast<unsigned>(value)>MACHINA_ADAPTIVE)throw Diagnostic("invalid tier");
        const auto status=x.runtime.state().status;
        if(status==Status::Halted||status==Status::Trapped)return 0;
        if(!fuel){
            interpret(i.m,i.p,x.runtime,fuel);
            return 0;
        }
        switch(value){
        case MACHINA_REFERENCE:interpret(i.m,i.p,x.runtime,fuel);break;
        case MACHINA_BASELINE:
            if(!x.baseline){auto o=i.policy.native;o.optimize=false;x.baseline=std::make_unique<Jit>(i.m,i.p,o);}
            x.baseline->run(x.runtime,fuel);break;
        case MACHINA_OPTIMIZED:
            if(!x.optimized){auto o=i.policy.native;o.optimize=true;x.optimized=std::make_unique<Jit>(i.m,i.p,o);}
            x.optimized->run(x.runtime,fuel);break;
        case MACHINA_ADAPTIVE:adaptive(i.m,i.p,x.runtime,fuel,i.policy);break;
        }return 0;
    });
}
int machina_execution_snapshot(const machina_execution* e,machina_snapshot* out){
    return protect(-1,[&]{const auto& s=must(e).runtime.state();must(out)={s.pc,s.steps,s.result,s.sp,static_cast<uint32_t>(s.status),static_cast<uint32_t>(s.error)};return 0;});
}
int machina_execution_slot(const machina_execution* e,uint64_t index,uint64_t* value){
    return protect(-1,[&]{const auto& s=must(e).runtime.state();if(index>=s.slot_cap)throw Diagnostic("slot out of range");must(value)=s.slots[index];return 0;});
}
int machina_execution_memory(const machina_execution* e,uint64_t index,uint64_t* value){
    return protect(-1,[&]{const auto& s=must(e).runtime.state();if(index>=s.memory_cap)throw Diagnostic("memory out of range");must(value)=s.memory[index];return 0;});
}
}
