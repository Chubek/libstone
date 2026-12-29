#pragma once
#include "sdk.hpp"
#include "plugin.h"
#include <dlfcn.h>
#include <filesystem>
namespace replgen {
namespace native_detail {
struct Module {
    void* handle{};
    const replgen_plugin_v1* descriptor{};
    ~Module(){
        if(descriptor&&descriptor->release)descriptor->release(descriptor->userdata);
        if(handle)::dlclose(handle);
    }
};
struct Output {
    std::string text;
    static void write(void* ctx,const char* data,std::size_t n) noexcept {
        try{
            auto& out=static_cast<Output*>(ctx)->text;
            if(data&&n)out.append(data,std::min(n,max_output-out.size()));
        }catch(...){}
    }
};
}
// Explicit trusted native load; no implicit search paths, no sandbox.
inline void load_native(Registry& registry,const std::filesystem::path& path) {
    auto owner=std::make_shared<native_detail::Module>();
    auto canonical=std::filesystem::canonical(path);
    owner->handle=::dlopen(canonical.c_str(),RTLD_NOW|RTLD_LOCAL);
    if(!owner->handle){auto* error=::dlerror();throw std::runtime_error(error?error:"dlopen failed");}
    auto entry=reinterpret_cast<replgen_entry_v1>(::dlsym(owner->handle,"replgen_register_v1"));
    if(!entry)throw std::runtime_error("missing replgen_register_v1");
    auto* p=entry();
    if(!p||p->abi!=REPLGEN_PLUGIN_ABI||p->size<sizeof(replgen_plugin_v1)||!p->name||
        p->count>128||(p->count&&!p->directives))throw std::runtime_error("invalid plugin ABI");
    owner->descriptor=p;
    auto copy=registry;
    for(std::size_t i=0;i<p->count;++i){
        auto binding=p->directives[i];
        if(!binding.name||!binding.run)throw std::runtime_error("invalid native directive");
        copy.directive(binding.name,[owner,binding](DirectiveContext& ctx,std::string_view args){
            if(ctx.cancelled)return Result{false,"Cancelled"};
            native_detail::Output out;
            auto rc=binding.run(owner->descriptor->userdata,args.data(),args.size(),native_detail::Output::write,&out);
            return Result{rc==0,std::move(out.text)};
        });
    }
    registry=std::move(copy);
}
}
