#include "objchain_sdk.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
int main(void) {
    ObjChainError error;
    ObjChainTarget target;
    assert(objchain_target_count()==3);
    assert(!objchain_target_find("elf64-x86-64",&target));
    assert(target.machine==EM_X86_64);
    uint32_t type;
    assert(!objchain_target_relocation(EM_X86_64,"R_X86_64_PC32",&type) && type==R_X86_64_PC32);
    ObjChainObject *o=objchain_object_create(target.machine,0,&error);
    assert(o);
    uint32_t text, data, function, value;
    assert(!objchain_section_create(o,".text",SHT_PROGBITS,SHF_ALLOC|SHF_EXECINSTR,16,&text,&error));
    assert(!objchain_section_create(o,".data",SHT_PROGBITS,SHF_ALLOC|SHF_WRITE,4,&data,&error));
    /* mov eax,[rip+disp32]; ret */
    const unsigned char code[]={0x8b,0x05,0,0,0,0,0xc3}, bytes[]={42,0,0,0};
    assert(!objchain_section_append(o,text,code,sizeof code,&error));
    assert(!objchain_section_append(o,data,bytes,sizeof bytes,&error));
    ObjChainSymbolInfo sym={"answer",text,0,sizeof code,ELF64_ST_INFO(STB_GLOBAL,STT_FUNC),0};
    assert(!objchain_symbol_define(o,&sym,&function,&error));
    sym=(ObjChainSymbolInfo){"value",data,0,sizeof bytes,ELF64_ST_INFO(STB_GLOBAL,STT_OBJECT),0};
    assert(!objchain_symbol_define(o,&sym,&value,&error));
    ObjChainRelocationInfo reloc={text,value,R_X86_64_PC32,2,-4};
    assert(!objchain_relocation_add(o,&reloc,&error));
    assert(!objchain_object_validate(o,&error));
    assert(objchain_section_count(o)==2 && objchain_symbol_count(o)==2 && objchain_relocation_count(o)==1);
    ObjChainSectionInfo info;
    assert(!objchain_section_get(o,text,&info) && info.size==sizeof code);
    char path[80]; snprintf(path,sizeof path,"sdk-%ld.o",(long)getpid());
    assert(!objchain_object_write(o,path,&error));
    ObjChainObject *round=objchain_object_read(path,&error);
    ObjChainSession *session=objchain_session_create(1);
    const char *files[]={path};
    size_t hits=0;
    char image[100]; snprintf(image,sizeof image,"%s.image",path);
    assert(session && !objchain_session_link(session,files,1,"answer",image,&hits,&error) && !hits);
    assert(!objchain_session_link(session,files,1,"answer",image,&hits,&error) && hits==1);
    assert(!objchain_section_append(o,data,bytes,sizeof bytes,&error));
    assert(!objchain_object_write(o,path,&error));
    assert(!objchain_session_link(session,files,1,"answer",image,&hits,&error) && !hits);
    objchain_session_destroy(session); unlink(image);
    unlink(path); assert(round && objchain_relocation_count(round)==1);
    objchain_object_destroy(o);
#if defined(__x86_64__)
    ObjChainImage *img=objchain_jit_load(round,&error);
    assert(img);
    void *p=objchain_jit_lookup(img,"answer");
    int (*answer)(void); memcpy(&answer,&p,sizeof answer);
    assert(p && answer()==42);
    int *v=objchain_jit_lookup(img,"value"); assert(v); *v=13; assert(answer()==13);
    objchain_jit_destroy(img);
#endif
    objchain_object_destroy(round);
    assert(!objchain_object_create(65535,0,&error) && error.message[0]);
    return 0;
}
