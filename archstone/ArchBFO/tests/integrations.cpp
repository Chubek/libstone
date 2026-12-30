#include <archbfo/integrations.hpp>
#include <array>
#include <cassert>
int main(int argc,char** argv){
    using namespace archbfo;
    require(argc==2,"format catalog required");
    auto registry=load_catalog(argv[1]);
    std::map<std::string,Bytes,std::less<>> blobs{{"text",{1,2,3,4}},{"names",{0,'.','t','e','x','t',0,'.','s','h','s','t','r','t','a','b',0}}};
    auto obj=build(registry.get("elf64le"),"relocatable_text",blobs,{{"machine",243}});
#ifdef ARCHBFO_OBJCHAIN
    ObjChainError error{};auto* target=objchain_object_create(243,0,&error);assert(target);
    uint32_t section;assert(!objchain_section_create(target,".text",SHT_PROGBITS,SHF_ALLOC|SHF_EXECINSTR,16,&section,&error));
    append_to_objchain(obj,obj.section(".text"),target,section);ObjChainSectionInfo info{};
    assert(!objchain_section_get(target,section,&info)&&info.size==4&&info.data[2]==3);
    objchain_object_destroy(target);
#endif
#ifdef ARCHBFO_GED
    ged::Runtime runtime;auto p=edir::reference_profile("rv64-mini");runtime.install(p);auto session=runtime.open(p.name);
    std::array<ged::Binding,3> bindings{uint64_t(1),uint64_t(2),edir::Symbol{"loop",0}};
    auto artifact=session.encode_symbolic("rv64.beq",bindings);
    auto bytes=resolve_instruction(obj,session,artifact,bindings,0x1000,[](std::string_view n)->std::optional<U>{return n=="loop"?std::optional<U>{0x1008}:std::nullopt;});
    auto decoded=session.decode(bytes);assert(decoded&&decoded.operands[2]==8);
#endif
#ifdef ARCHBFO_WEIGHSTONE
    for(I i=-100;i<=100;++i){auto& rel=relocation(*registry.get("elf64le"),62,2);assert(relocation_value(rel,100,i,100)==checked_relocation(rel,100,i,100));}
#endif
}
