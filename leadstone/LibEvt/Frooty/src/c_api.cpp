#include <libevt/evt.hpp>
#include <libevt/frooty.h>
#include <libevt/frooty.hpp>

#include <algorithm>
#include <cstring>

namespace frooty=libevt::frooty;

struct evt_frooty_program {
    frooty::LoopIR ir;
    frooty::PolicyProof proof;
};

namespace {
void write_diagnostic(char* out,size_t size,const char* text) noexcept{
    if(!out||!size)return;
    auto length=std::min(size-1,std::strlen(text));
    std::memcpy(out,text,length);
    out[length]='\0';
}

template<class Function>
int with_diagnostic(char* diagnostic,size_t size,Function function) noexcept{
    write_diagnostic(diagnostic,size,"");
    try{
        function();
        return EVT_OK;
    }catch(const libevt::Error& e){
        write_diagnostic(diagnostic,size,e.what());
        return e.status();
    }catch(const std::bad_alloc&){
        write_diagnostic(diagnostic,size,evt_strerror(EVT_ENOMEM));
        return EVT_ENOMEM;
    }catch(const std::exception& e){
        write_diagnostic(diagnostic,size,e.what());
        return EVT_EINVAL;
    }catch(...){
        write_diagnostic(diagnostic,size,evt_strerror(EVT_EBACKEND));
        return EVT_EBACKEND;
    }
}
}

int evt_frooty_compile(const char* source,size_t size,evt_frooty_program** out,
                       char* diagnostic,size_t diagnostic_size){
    if(out)*out=nullptr;
    return with_diagnostic(diagnostic,diagnostic_size,[&]{
        if(!out||!source)throw libevt::Error(EVT_EINVAL);
        auto program=std::make_unique<evt_frooty_program>();
        program->ir=frooty::parse({source,size});
        program->proof=frooty::compile(program->ir);
        *out=program.release();
    });
}

void evt_frooty_program_free(evt_frooty_program* program){
    delete program;
}

int evt_frooty_execute(const evt_frooty_program* program,evt_backend backend,
                       const evt_frooty_binding* bindings,size_t binding_count,
                       evt_frooty_handler callback,void* userdata,
                       char* diagnostic,size_t diagnostic_size){
    return with_diagnostic(diagnostic,diagnostic_size,[&]{
        if(!program||(!bindings&&binding_count))throw libevt::Error(EVT_EINVAL);
        if(binding_count>frooty::Limits{}.workers)throw libevt::Error(EVT_ELIMIT);
        frooty::WorkerBindings descriptors;
        for(size_t i=0;i<binding_count;++i){
            const auto& binding=bindings[i];
            if(!binding.name||!*binding.name||!descriptors.emplace(binding.name,binding.descriptor).second)
                throw std::invalid_argument("Frooty: empty or duplicate descriptor binding");
        }
        frooty::Handler handler;
        if(callback)handler=[&](const frooty::Event& event,uint64_t observed){
            const bool worker=!event.worker.empty();
            evt_frooty_event view{worker?EVT_FROOTY_WORKER:EVT_FROOTY_TIMER,
                worker?event.worker.c_str():event.timer.c_str(),event.payload.c_str(),
                event.time,observed,event.status,event.events};
            if(callback(&view,userdata)!=0)throw libevt::Error(EVT_ECALLBACK);
        };
        frooty::execute_with_workers(program->ir,program->proof,backend,descriptors,std::move(handler));
    });
}
