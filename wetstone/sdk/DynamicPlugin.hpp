#pragma once
#include "Analysis.hpp"
#include "plugin.h"
#include "../semantic-ir/TypedWire.hpp"
#include <dlfcn.h>
#include <memory>
#include <cstring>
namespace wetstone::sdk {
class DynamicPlugin {
    struct Library {
        void* handle;
        explicit Library(const std::string& path):handle(dlopen(path.c_str(),RTLD_NOW|RTLD_LOCAL)){
            if(!handle){const char* error=dlerror();throw std::runtime_error(error?error:"dlopen failed");}
        }
        ~Library(){if(handle)dlclose(handle);}
        Library(const Library&)=delete;Library& operator=(const Library&)=delete;
    };
    std::shared_ptr<Library> lib_;
    const wetstone_plugin_v1* descriptor_;
    struct HostContext {Context& context;std::string name;std::map<std::string,std::string> pending;std::size_t bytes=0;bool invalid=false;};
    static int spend(void* p,std::size_t n)noexcept{
        auto& host=*static_cast<HostContext*>(p);
        if(host.context.spend(n))return 1;host.invalid=true;return 0;
    }
    static int publish(void* p,const char* key,std::size_t k,const char* value,std::size_t v)noexcept{
        auto& host=*static_cast<HostContext*>(p);
        try{
            if(!key||!value||!k||k>256||v>4*1024*1024||host.bytes>8*1024*1024-k-v){host.invalid=true;return 0;}
            std::string full=host.name+"/"+std::string(key,k);
            if(full.find('\0')!=std::string::npos){host.invalid=true;return 0;}
            host.bytes+=k+v;host.pending.insert_or_assign(std::move(full),std::string(value,v));return 1;
        }catch(...){host.invalid=true;return 0;}
    }
    static int lookup(void* p,const char* key,std::size_t k,const char** value,std::size_t* v)noexcept{
        try{
            if(!key||!value||!v||k>1024)return 0;
            auto& host=*static_cast<HostContext*>(p);
            auto it=host.context.facts.values.find(std::string(key,k));if(it==host.context.facts.values.end())return 0;
            auto s=std::any_cast<std::string>(&it->second);if(!s)return 0;*value=s->data();*v=s->size();return 1;
        }catch(...){return 0;}
    }
public:
    explicit DynamicPlugin(const std::string& path):lib_(std::make_shared<Library>(path)){
        dlerror();auto sym=dlsym(lib_->handle,"wetstone_plugin_entry");const char* error=dlerror();
        if(error||!sym)throw std::runtime_error("missing wetstone_plugin_entry");
        auto fn=reinterpret_cast<wetstone_plugin_entry_fn>(sym);descriptor_=fn();
        if(!descriptor_||descriptor_->abi!=WETSTONE_PLUGIN_ABI||!descriptor_->name||!*descriptor_->name||
           !descriptor_->version||!*descriptor_->version||!descriptor_->run||descriptor_->dependency_count>1024||
           (descriptor_->dependency_count&&!descriptor_->dependencies))throw std::invalid_argument("unsupported plugin descriptor");
    }
    std::string version()const{return descriptor_->version;}
    Pass pass()const{
        std::string name=descriptor_->name;
        if(name.size()>256||name.find('/')!=std::string::npos)throw std::invalid_argument("invalid plugin name");
        std::vector<std::string> deps;
        for(std::size_t i=0;i<descriptor_->dependency_count;++i){
            auto d=descriptor_->dependencies[i];if(!d||!*d)throw std::invalid_argument("invalid plugin dependency");deps.emplace_back(d);
        }
        auto keep_alive=lib_;auto descriptor=descriptor_;
        return {name,std::move(deps),[keep_alive,descriptor,name](Context& c){
            HostContext host{c,name,{},0,false};
            wetstone_plugin_host_v1 callbacks{&host,spend,publish,lookup};
            auto wire=semantic::typed_wire(c.function);
            int code=descriptor->run(&callbacks,wire.data(),wire.size());
            bool complete=code==0&&!host.invalid;
            if(code==0||code==1)for(auto& [key,v]:host.pending)c.facts.put(key,std::move(v));
            return Evidence{Status::Unknown,{"native plugin output; no independent proof"},code>1||code<0?"plugin failed":"plugin analysis",complete};
        }};
    }
    void attach(Registry& registry)const{registry.add(pass());}
};
}
