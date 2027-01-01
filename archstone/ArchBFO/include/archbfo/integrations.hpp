#pragma once
#include "archbfo.hpp"
#ifdef ARCHBFO_WEIGHSTONE
#include <Weighstone/CCINT/BigInt.hpp>
namespace archbfo {
inline U checked_relocation(const Reloc& r,U symbol,I addend,U place){
    require(r.field==RelocField::plain&&!r.bias,"encoded relocation requires native bitfield evaluator");
    using namespace weighstone::ccint;
    BigInt value=BigInt(r.s)*symbol+BigInt(r.a)*addend+BigInt(r.p)*place;
    unsigned bits=8*r.width;
    require(bits==8||bits==16||bits==32||bits==64,"invalid relocation width");
    BigInt low=0,high=power_of_two(bits)-1;
    if(r.sign){low=-power_of_two(bits-1);high=power_of_two(bits-1)-1;}
    require(value>=low&&value<=high,"relocation overflow");
    return euclidean_mod(value,power_of_two(bits)).convert_to<U>();
}
}
#endif
#ifdef ARCHBFO_GED
#include <ged/runtime.hpp>
namespace archbfo {
inline Bytes resolve_instruction(const Object& obj,const ged::Session& session,
     const ged::EncodeResult& artifact,std::span<const ged::Binding> bindings,U pc,const edir::SymbolResolver& resolve){
    auto machine=obj.metadata.at("machine");auto arch=session.profile().architecture;
    require((machine==62&&(arch=="x86_64"||arch=="amd64"||arch=="x86-64"))||
            (machine==183&&arch=="aarch64")||(machine==243&&arch=="riscv64"),"GED target mismatch");
    require(obj.format->bits==64&&obj.format->endian==Endian::little&&session.profile().byte_order==edir::ByteOrder::little,"GED object ABI mismatch");
    auto result=session.relocate(artifact,bindings,pc,resolve);require(bool(result)&&result.fixups.empty(),"unresolved GED instruction");return result.bytes;
}
}
#endif
#ifdef ARCHBFO_OBJCHAIN
#include <objchain_sdk.h>
namespace archbfo {
inline void append_to_objchain(const Object& obj,const Entity& section,ObjChainObject* out,uint32_t target){
    require(out&&section.role==Role::section&&obj.format->name=="elf64le","ObjChain requires ELF64LE section");
    ObjChainTarget t{};require(!objchain_object_target(out,&t,nullptr)&&t.machine==obj.metadata.at("machine")&&t.bits==64,"ObjChain target mismatch");
    // Only copy unrelocated bytes. ObjChain still owns linking.
    for(auto* r:obj.select(Role::relocation))require(r->get("section")!=section.get("index"),"section has relocations");
    auto v=obj.contents(section);require(v.size()==section.get("size"),"non-file-backed section");
    ObjChainError error{};require(objchain_section_append(out,target,v.data(),v.size(),&error)==0,error.message);
}
}
#endif
