#include <kerncc/kerncc.h>
#include <kerncc/kerncc.hpp>
#include <memory>
#include <cstring>
using namespace millstone::kerncc;
struct kerncc_context {
    Parameters p;
    std::vector<Filter> filters;
    std::string error;
    bool running=false;
};
struct kerncc_result {std::string bytes;};
namespace {
Parameters preset(kerncc_preset p) {
    if(p==KERNCC_ONE_AND_DONE)return Parameters::one_and_done();
    if(p==KERNCC_EVER_LASTING)return Parameters::ever_lasting();
    throw Error("invalid KernCC preset");
}
kerncc_parameters export_parameters(const Parameters& p) {
    auto k=p.preset==Preset::EverLasting?KERNCC_EVER_LASTING:KERNCC_ONE_AND_DONE;
    return {KERNCC_ABI_VERSION,sizeof(kerncc_parameters),k,p.limits.bytes,p.limits.nodes,
        p.limits.edges,p.limits.depth,p.collect_analysis,p.retain_filter_history,p.allow_system_includes,
        p.allow_incomplete_semantics,p.export_static_inline,p.native_optimization};
}
template<class F> int protect(kerncc_context* c,F fn) noexcept {
    if(!c||c->running)return 0;
    try{fn();c->error.clear();return 1;}
    catch(const std::exception& e){try{c->error=e.what();}catch(...){}return 0;}
    catch(...){try{c->error="unknown KernCC failure";}catch(...){}return 0;}
}
struct Buffer {std::string bytes;size_t limit;bool failed=false;};
int write(void* ctx,const void* bytes,size_t size) noexcept {
    auto& out=*static_cast<Buffer*>(ctx);
    if(out.failed||(!bytes&&size)||size>out.limit-out.bytes.size()){out.failed=true;return 0;}
    try {if(size)out.bytes.append(static_cast<const char*>(bytes),size);return 1;}
    catch(...){out.failed=true;return 0;}
}
} // namespace
extern "C" {
uint32_t kerncc_abi_version(void){return KERNCC_ABI_VERSION;}
int kerncc_preset_parameters(kerncc_preset k,kerncc_parameters* out) {
    if(!out)return 0;
    try{*out=export_parameters(preset(k));return 1;}
    catch(...){return 0;}
}
kerncc_context* kerncc_create(kerncc_preset p) {
    try{return new kerncc_context{preset(p),{}, {},false};}catch(...){return nullptr;}
}
void kerncc_destroy(kerncc_context* c){if(c&&!c->running)delete c;}
const char* kerncc_error(const kerncc_context* c){return c?c->error.c_str():"null KernCC context";}
size_t kerncc_error_copy(const kerncc_context* c,char* dest,size_t capacity) {
    if(capacity&&!dest)return 0;
    const char* s=kerncc_error(c);
    const size_t n=std::strlen(s);
    if(capacity) {
        const size_t copied=n<capacity-1?n:capacity-1;
        std::memcpy(dest,s,copied);
        dest[copied]='\0';
    }
    return n+1;
}
int kerncc_configure(kerncc_context* c,const kerncc_parameters* p) {
    return protect(c,[&]{
        if(!p||p->size!=sizeof(*p)||p->version!=KERNCC_ABI_VERSION||
           !p->max_bytes||!p->max_nodes||!p->max_edges||!p->max_depth||p->native_optimization>3)
            throw Error("invalid KernCC parameters");
        auto next=c->p;next.preset=preset(p->preset).preset;
        next.limits={p->max_bytes,p->max_nodes,p->max_edges,p->max_depth};
        next.collect_analysis=p->collect_analysis;next.retain_filter_history=p->retain_filter_history;
        next.allow_system_includes=p->allow_system_includes;
        next.allow_incomplete_semantics=p->allow_incomplete_semantics;
        next.export_static_inline=p->export_static_inline;next.native_optimization=p->native_optimization;
        c->p=std::move(next);
    });
}
int kerncc_get_parameters(kerncc_context* c,kerncc_parameters* out) {
    return protect(c,[&]{
        if(!out)throw Error("null KernCC parameters output");
        *out=export_parameters(c->p);
    });
}
int kerncc_include(kerncc_context* c,const char* x){return protect(c,[&]{if(!x||!*x)throw Error("empty include");c->p.includes.emplace_back(x);});}
int kerncc_define(kerncc_context* c,const char* x){return protect(c,[&]{if(!x||!*x)throw Error("empty define");c->p.defines.emplace_back(x);});}
int kerncc_export(kerncc_context* c,const char* x){return protect(c,[&]{if(!x||!am8::kernir::identifier(x))throw Error("invalid export");c->p.exports.emplace_back(x);});}
int kerncc_add_filter(kerncc_context* c,const char* name,kerncc_filter fn,void* user) {
    return protect(c,[&] {
        if(!name||!*name||!fn)throw Error("invalid filter");
        for(auto& f:c->filters)if(f.name==name)throw Error("duplicate filter");
        c->filters.push_back({name,[c,fn,user](const Input& in){
            Buffer b{{},c->p.limits.bytes,false};
            if(!fn(user,in.filename.c_str(),in.bytes.data(),in.bytes.size(),write,&b)||b.failed)
                throw Error("C filter failed");
            return std::move(b.bytes);
        }});
    });
}
int kerncc_clear_filters(kerncc_context* c) {
    return protect(c,[&]{c->filters.clear();});
}
int kerncc_compile(kerncc_context* c,const char* name,const char* filename,const void* source,size_t size,int binary,kerncc_result** out) {
    if(out)*out=nullptr;
    return protect(c,[&] {
        if(!out||!name||!filename||(!source&&size)||size>c->p.limits.bytes)throw Error("invalid compile input");
        struct Running {kerncc_context* c;~Running(){c->running=false;}} guard{c};c->running=true;
        Compiler cc(c->p);for(auto& f:c->filters)cc.add_filter(f);
        auto m=cc.compile({name,filename,size?std::string(static_cast<const char*>(source),size):std::string{}});
        auto result=std::make_unique<kerncc_result>();
        result->bytes=binary?am8::kernir::encode_binary(m,c->p.limits):am8::kernir::encode(m,c->p.limits);
        *out=result.release();
    });
}
const void* kerncc_result_data(const kerncc_result* r){return r?r->bytes.data():nullptr;}
size_t kerncc_result_size(const kerncc_result* r){return r?r->bytes.size():0;}
void kerncc_result_destroy(kerncc_result* r){delete r;}
}
