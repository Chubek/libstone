#include "abi_internal.hpp"
#include <archlld/loader.hpp>
using namespace archlld;
using namespace archlld::detail;
struct archlld_library {loader::SystemLibrary library; std::vector<loader::SystemLibrary::SymbolLease> leases;};
extern "C" int archlld_virtual_load(archlld_context* c,const archlld_input* i,const char* format,uint64_t requested,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!i)throw std::runtime_error("missing input");
        auto object=c->registry.open(input(*i),format?format:"");
        auto image=loader::inspect(object);
        loader::AddressSpace space;
        auto plan=space.plan(i->name,image,requested?std::optional<uint64_t>(requested):std::nullopt);
        space.commit(plan);
        auto lease=space.lease(i->name);
        std::ostringstream s;s<<"{\"mode\":\"virtual\",\"format\":"<<quote(image.format)<<",\"base\":"<<lease.base()<<",\"preferred_base\":"<<image.preferred_base<<",\"source_entry\":"<<image.entry<<",\"version\":"<<lease.version()<<",\"imports_bound\":false,\"initialized\":false,\"regions\":[";
        DependencyGraph g;g.vertex(i->name);
        bool comma=false;
        for(auto& region:image.regions){
            auto address=archbfo::add(lease.base(),region.address-image.preferred_base);
            if(comma)s<<',';comma=true;s<<"{\"address\":"<<address<<",\"size\":"<<region.size<<",\"file_size\":"<<region.contents.size()<<",\"permissions\":"<<region.permissions<<"}";
            g.edge(i->name,"region:"+std::to_string(address),"maps");
        }
        s<<"],\"imports\":[";comma=false;
        for(auto& import:image.imports){if(comma)s<<',';comma=true;s<<quote(import);g.edge(i->name,"import:"+import,"requires");}
        s<<"]}";r.report=s.str();graph(r,g);
    });
}
extern "C" int archlld_system_open(archlld_context* c,const char* path,archlld_library** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!path||!out)throw std::runtime_error("missing path or output");*out=new archlld_library{loader::SystemLibrary::open(path),{}};});
}
extern "C" int archlld_system_symbol(archlld_context* c,archlld_library* lib,const char* name,void** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!lib||!name||!out)throw std::runtime_error("missing symbol request");if(lib->leases.size()>=65536)throw std::runtime_error("symbol lease limit");auto lease=lib->library.symbol(name);auto address=lease.address();lib->leases.push_back(std::move(lease));*out=address;});
}
extern "C" void archlld_system_close(archlld_library* lib){delete lib;}
struct archlld_space {loader::AddressSpace space;};
struct archlld_plan {loader::AddressSpace::Plan plan;};
struct archlld_lease {loader::AddressSpace::Lease lease;};
extern "C" archlld_space* archlld_space_new(){try{return new archlld_space;}catch(...){return nullptr;}}
extern "C" void archlld_space_free(archlld_space* s){delete s;}
extern "C" void archlld_plan_free(archlld_plan* p){delete p;}
extern "C" void archlld_lease_free(archlld_lease* l){delete l;}
extern "C" uint64_t archlld_space_version(const archlld_space* s){try{return s?s->space.version():0;}catch(...){return 0;}}
extern "C" int archlld_space_plan(archlld_context* c,archlld_space* s,const archlld_input* i,const char* format,uint64_t base,archlld_plan** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!s||!i||!out)throw std::runtime_error("missing load request");auto obj=c->registry.open(input(*i),format?format:"");
        auto image=loader::inspect(obj);*out=new archlld_plan{s->space.plan(i->name,image,base?std::optional<uint64_t>(base):std::nullopt)};});
}
extern "C" int archlld_space_commit(archlld_context* c,archlld_space* s,const archlld_plan* p){
    return invoke(c,[&]{if(!s||!p)throw std::runtime_error("missing plan");s->space.commit(p->plan);});
}
extern "C" int archlld_space_commit_batch(archlld_context* c,archlld_space* s,const archlld_plan*const* plans,size_t count){
    return invoke(c,[&]{if(!s||!plans||!count||count>1024)throw std::runtime_error("invalid load batch");std::vector<loader::AddressSpace::Plan> copy;copy.reserve(count);
        for(size_t i=0;i<count;++i){if(!plans[i])throw std::runtime_error("missing batch plan");copy.push_back(plans[i]->plan);}s->space.commit_batch(copy);});
}
extern "C" int archlld_space_lease(archlld_context* c,archlld_space* s,const char* name,archlld_lease** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!s||!name||!out)throw std::runtime_error("missing lease request");*out=new archlld_lease{s->space.lease(name)};});
}
extern "C" int archlld_space_unload(archlld_context* c,archlld_space* s,const char* name){
    return invoke(c,[&]{if(!s||!name)throw std::runtime_error("missing unload request");s->space.unload(name);});
}
extern "C" int archlld_lease_read(archlld_context* c,const archlld_lease* l,uint64_t address,size_t count,archlld_result** out){
    return result(c,out,[&](archlld_result& r){if(!l)throw std::runtime_error("missing lease");r.bytes=loader::AddressSpace::read(l->lease,address,count);r.report="{\"mode\":\"guest-read\",\"size\":"+std::to_string(count)+"}";});
}
namespace {
class CallbackResolver final: public loader::GuestResolver{
    archlld_guest_resolver callback_;void* user_;
public:
    CallbackResolver(archlld_guest_resolver callback,void* user):callback_(callback),user_(user){}
    std::optional<loader::Address> resolve(std::string_view module,std::string_view symbol)const override{
        if(!callback_)return std::nullopt;
        uint64_t address=0;std::string m(module),s(symbol);
        if(callback_(user_,m.c_str(),s.c_str(),&address))return std::nullopt;
        return address;
    }
};
}
extern "C" int archlld_space_prepare_pe(archlld_context* c,archlld_space* s,const archlld_input* i,const char* format,uint64_t base,archlld_guest_resolver cb,void* user,archlld_plan** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!s||!i||!out)throw std::runtime_error("missing PE request");
        auto obj=c->registry.open(input(*i),format?format:"");CallbackResolver resolver(cb,user);
        auto image=loader::prepare_pe(obj,base,resolver);*out=new archlld_plan{s->space.plan(i->name,image,image.preferred_base)};});
}
