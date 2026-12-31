#include <archlld/native_provider.hpp>
#include "abi_internal.hpp"
#include "link_abi_internal.hpp"
#ifdef ARCHLLD_WITH_OBJCHAIN
#include "objchain.h"
#include "objchain_api.h"
#include <cstdlib>
#endif
namespace archlld {
bool native_provider_available() noexcept {
#ifdef ARCHLLD_WITH_OBJCHAIN
    return true;
#else
    return false;
#endif
}
Bytes native_link(const archbfo::Registry& reg,const std::vector<Input>& inputs,NativeMode mode,std::string_view entry,const std::vector<std::string>& needed){
#ifdef ARCHLLD_WITH_OBJCHAIN
    archbfo::require(!inputs.empty()&&inputs.size()<=16384&&needed.size()<=1024,"native provider count limit");
    archbfo::require(mode==NativeMode::partial||mode==NativeMode::shared||mode==NativeMode::pie,"invalid native provider mode");
    archbfo::require(mode!=NativeMode::partial||needed.empty(),"partial links have no dynamic dependencies");
    archbfo::require(mode!=NativeMode::pie||(!entry.empty()&&entry!="-"&&entry.find('\0')==entry.npos),"invalid PIE entry");
    char dir[]="/tmp/archlld-native-XXXXXX";auto* temp=mkdtemp(dir);archbfo::require(temp,"cannot create native provider workspace");
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);}} cleanup{temp};
    std::vector<std::string> paths;U total=0;
    for(size_t i=0;i<inputs.size();++i){
        auto& input=inputs[i];total=archbfo::add(total,input.bytes.size());archbfo::require(total<=64u<<20,"native provider input budget");
        auto object=reg.open(input.bytes);archbfo::require(object.format->name=="ar"||(object.format->name=="elf64le"&&object.metadata.at("type")==1),"native provider accepts ELF64 ET_REL and archives");
        auto filename=(cleanup.path/("input-"+std::to_string(i)+".o")).string();
        archbfo::save_file(filename,input.bytes);paths.push_back(std::move(filename));
    }
    auto output=(cleanup.path/"output").string();
    if(mode==NativeMode::partial){
        std::vector<const char*> args;for(auto& path:paths)args.push_back(path.c_str());
        ObjChainError error{};if(objchain_link_relocatable(output.c_str(),args.data(),args.size(),&error))throw std::runtime_error(error.message);
    }else{
        paths.push_back("--");for(auto& name:needed){archbfo::require(!name.empty()&&name.size()<=4096&&name.find('\0')==name.npos,"invalid DT_NEEDED name");paths.push_back(name);}
        std::vector<char*> args;for(auto& path:paths)args.push_back(path.data());
        auto start=mode==NativeMode::shared?std::string("-"):std::string(entry);OcError error{};
        if(oc_dynamic(output.c_str(),start.c_str(),static_cast<int>(args.size()),args.data(),&error))throw std::runtime_error(error.text);
    }
    auto bytes=archbfo::load_file(output,64u<<20);auto object=reg.open(bytes,"elf64le");
    archbfo::require(object.metadata.at("type")== (mode==NativeMode::partial?1u:3u),"native provider output type mismatch");
    for(auto* segment:object.select(archbfo::Role::segment))if(segment->get("type")==1){
        archbfo::require(segment->get("file_size")<=segment->get("size")&&(segment->get("flags")&3)!=3,"native provider violates mapping constraints");
    }
    return bytes;
#else
    (void)reg;(void)inputs;(void)mode;(void)entry;(void)needed;throw std::runtime_error("ArchLLD built without ObjChain native provider");
#endif
}
}
extern "C" int archlld_native_available(){return archlld::native_provider_available();}
extern "C" int archlld_native_link(archlld_context* c,const archlld_input* in,size_t count,int mode,const char* entry,const char*const* needed,size_t n,archlld_result** out){
    using namespace archlld;
    return detail::result(c,out,[&](archlld_result& r){
        if(mode<0||mode>2||!entry||n>1024||(n&&!needed))throw std::runtime_error("invalid native link options");
        std::vector<std::string> libs;for(size_t i=0;i<n;++i){if(!needed[i])throw std::runtime_error("missing needed name");libs.emplace_back(needed[i]);}
        auto inputs=detail::inputs(in,count);r.bytes=native_link(c->registry,inputs,static_cast<NativeMode>(mode),entry,libs);
        archlld_input image{"image",r.bytes.data(),r.bytes.size()};archlld_result* view=nullptr;
        if(archlld_inspect(c,&image,"elf64le",&view))throw std::runtime_error(c->error);
        std::unique_ptr<archlld_result,decltype(&archlld_result_free)> inspected(view,archlld_result_free);
        r.report="{\"provider\":\"objchain\",\"proof_policy\":\"structural\",\"image\":"+inspected->report+"}";r.dot=inspected->dot;r.gbin=inspected->gbin;
    });
}
