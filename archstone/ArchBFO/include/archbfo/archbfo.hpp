#pragma once
#include "runtime.hpp"
#include "bfoir.hpp"
#include "relocation.hpp"
namespace archbfo {
inline Registry load_catalog(const std::filesystem::path& dir,Limits l={}){
    Registry registry;
    for(auto& x:std::filesystem::directory_iterator(dir)){
        if(x.is_regular_file()&&(x.path().extension()==".abfo"||x.path().extension()==".bfoir"))
            registry.install(load_descriptor(x.path(),l));
    }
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
