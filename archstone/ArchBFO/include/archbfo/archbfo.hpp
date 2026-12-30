#pragma once
#include "runtime.hpp"
#include "bfoir.hpp"
#include "relocation.hpp"
namespace archbfo {
inline Registry load_catalog(const std::filesystem::path& dir,Limits l={}){
    Registry registry;std::map<std::string,std::string,std::less<>> pending;
    for(auto& x:std::filesystem::directory_iterator(dir)){
        if(!x.is_regular_file())continue;
        if(x.path().extension()==".bfoir")registry.install(load_descriptor(x.path(),l));
        else if(x.path().extension()==".abfo"){
            auto s=as_text(load_file(x.path(),l.descriptor));Parser parser(s,l);parser.expect("format");auto name=parser.id();
            require(pending.emplace(std::move(name),std::move(s)).second,"duplicate source descriptor");
        }
    }
    std::set<std::string> active,done;
    std::function<Descriptor(std::string_view)> resolve=[&](std::string_view name)->Descriptor{
        auto key=std::string(name);auto it=pending.find(key);
        if(it==pending.end()||done.contains(key))return *registry.get(key);
        require(active.size()<64&&active.insert(key).second,"cyclic descriptor inheritance");
        auto d=derive(it->second,resolve,l);registry.install(d);active.erase(key);done.insert(key);return d;
    };
    for(auto& [key,source]:pending)(void)resolve(key);
    require(!registry.formats().empty(),"empty format registry");return registry;
}
inline View interface_section(const Object& obj){
    return obj.contents(obj.section(".interface"));
}
// Trusted provider API. A plugin returns a descriptor; the host checks it.
constexpr unsigned sdk_version=1;
struct Provider {
    virtual ~Provider()=default;
    virtual unsigned version()const noexcept=0;
    virtual std::vector<Descriptor> descriptors()const=0;
};
inline void install_provider(Registry& registry,const Provider& provider){
    require(provider.version()==sdk_version,"provider ABI mismatch");
    Registry next=registry;for(auto& d:provider.descriptors())next.install(std::move(d));registry=std::move(next);
}
}
