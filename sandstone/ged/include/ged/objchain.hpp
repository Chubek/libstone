#ifndef SANDSTONE_GED_OBJCHAIN_HPP
#define SANDSTONE_GED_OBJCHAIN_HPP
#include <ged/runtime.hpp>
#if __has_include(<objchain/objchain_sdk.h>)
#include <objchain/objchain_sdk.h>
#else
#include <objchain_sdk.h>
#endif
#include <cstdio>
namespace ged {
// Only the verified, standalone concrete-instruction boundary is bridged.
// ObjChain retains ownership of ELF sections, relocations and layout.
inline int append_instruction(ObjChainObject* object,uint32_t section,const Session& session,
                              const EncodeResult& artifact,ObjChainError* error=nullptr){
    auto fail=[&](const char* msg){if(error)std::snprintf(error->message,sizeof(error->message),"%s",msg);return -1;};
    if(!object||!artifact||!artifact.fixups.empty()||artifact.bytes.empty())return fail("GED requires resolved instruction");
    ObjChainTarget target{};if(objchain_object_target(object,&target,nullptr))return fail("unknown ObjChain target");
    auto& arch=session.profile().architecture;
    bool match=(target.machine==EM_RISCV&&arch=="riscv64")||(target.machine==EM_AARCH64&&arch=="aarch64")||
               (target.machine==EM_X86_64&&(arch=="x86_64"||arch=="amd64"||arch=="x86-64"));
    if(!match||target.bits!=64||session.profile().byte_order!=edir::ByteOrder::little)
        return fail("GED profile and ELF target differ");
    auto d=session.decode(artifact.bytes);
    auto* f=edir::find_form(session.profile(),artifact.form_id);
    if(!f||!d||d.consumed!=artifact.bytes.size()||!d.lookahead.empty()||
       d.form_id!=(f->alias_of.empty()?f->id:f->alias_of))
        return fail("GED artifact does not decode as declared");
    return objchain_section_append(object,section,artifact.bytes.data(),artifact.bytes.size(),error);
}
inline int append_resolved(ObjChainObject* object,uint32_t section,const Session& session,
                           const EncodeResult& artifact,std::span<const Binding> bindings,
                           uint64_t instruction_address,const edir::SymbolResolver& resolver,
                           ObjChainError* error=nullptr) {
    auto r=session.relocate(artifact,bindings,instruction_address,resolver);
    return append_instruction(object,section,session,r,error);
}
}
#endif
