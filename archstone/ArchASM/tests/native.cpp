#include <archasm/native.h>
#include <cassert>
#include <cstring>
#include <string>
#include <iostream>
#define CHECK(x) do {if(!(x)){std::cerr<<__LINE__<<": "<<#x<<": "<<aa_native_error()<<'\n';return 1;}}while(0)
struct Owned {aa_buffer b{};~Owned(){aa_buffer_free(&b);}};
int main(int argc,char** argv){
    CHECK(argc==2);std::string root=argv[1];
    CHECK(aa_native_abi_version()==ARCHASM_NATIVE_ABI);
    const char* text="{% for i=1,data.n do %}{{ i }}{% end %}";
    aa_define def{"n",nullptr,3,1};Owned render;
    CHECK(aa_preprocess(text,std::strlen(text),"test.qmr",nullptr,&def,1,&render.b)==0);
    CHECK(std::string(reinterpret_cast<char*>(render.b.data),render.b.size)=="123");
    const char* tokens1[]={"mov","REG",",","REG"},*tokens2[]={"not","REG"};
    aa_syntax_rule rules[]={{tokens1,4},{tokens2,2}};
    auto syntax=aa_syntax_compile(rules,2);CHECK(syntax);
    size_t index=9;CHECK(aa_syntax_match(syntax,tokens1,4,&index)==0&&index==0);
    CHECK(aa_syntax_match(syntax,tokens2,2,&index)==0&&index==1);
    CHECK(aa_syntax_match(syntax,tokens2,1,&index)==1);aa_syntax_free(syntax);
    CHECK(!aa_syntax_compile(rules,0));
    aa_syntax_rule conflict[]={{tokens1,4},{tokens1,4}};CHECK(!aa_syntax_compile(conflict,2));
    uint8_t instruction[]={0x48,0x89,0xd8},data[8]={};
    aa_section sections[]={{".text",instruction,3,3,16,6,0},{".data",data,8,8,8,3,0}};
    aa_symbol symbols[]={{"routine",0,0,3,1,2,0}};
    aa_relocation reloc{1,0,1,8,0,3};
    aa_object_plan plan{1,64,0,62,0,sections,2,symbols,1,&reloc,1};
    Owned elf,coff,macho;
    auto ep=root+"/elf64le.abfo";CHECK(aa_emit_elf(ep.c_str(),&plan,&elf.b)==0);
    CHECK(aa_verify_object(ep.c_str(),elf.b.data,elf.b.size)==0);
    plan.machine=0x8664;auto cp=root+"/coff64.abfo";CHECK(aa_emit_coff(cp.c_str(),&plan,&coff.b)==0);
    CHECK(aa_verify_object(cp.c_str(),coff.b.data,coff.b.size)==0);
    plan.machine=0x01000007;reloc.type=0;auto mp=root+"/macho64le.abfo";CHECK(aa_emit_macho(mp.c_str(),&plan,&macho.b)==0);
    CHECK(aa_verify_object(mp.c_str(),macho.b.data,macho.b.size)==0);
    // Exercise short input spans and descriptor mismatches under the native sanitizers.
    for(size_t size=0;size<20;++size){
        CHECK(aa_verify_object(ep.c_str(),elf.b.data,size)!=0);
        CHECK(aa_verify_object(cp.c_str(),coff.b.data,size)!=0);
        CHECK(aa_verify_object(mp.c_str(),macho.b.data,size)!=0);
    }
    CHECK(aa_verify_object(ep.c_str(),coff.b.data,coff.b.size)!=0);
    CHECK(aa_verify_object(cp.c_str(),macho.b.data,macho.b.size)!=0);
    CHECK(aa_verify_object(mp.c_str(),elf.b.data,elf.b.size)!=0);
    reloc.offset=7;Owned invalid;CHECK(aa_emit_macho(mp.c_str(),&plan,&invalid.b)!=0&&!invalid.b.data);
    aa_debug_row rows[]={{0,0,3,4,0,"sample.s"},{0,1,3,5,0,"sample.s"}};
    Owned debug,fixups;
    CHECK(aa_debug_line(rows,2,8,0,&debug.b,&fixups.b)==0);
    CHECK(debug.b.size>30&&fixups.b.size==sizeof(aa_debug_fixup));
    aa_debug_fixup f{};std::memcpy(&f,fixups.b.data,sizeof(f));CHECK(f.section==0&&f.reserved==0&&f.offset+8<=debug.b.size);
    rows[1].offset=4;Owned bad,badf;CHECK(aa_debug_line(rows,2,8,0,&bad.b,&badf.b)!=0);
    return 0;
}
