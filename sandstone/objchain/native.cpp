#include "objchain.h"
#include <vector>
#include <string>
#include <cstring>
#include <stdexcept>
#include <algorithm>
#include <cstdlib>
namespace {
using namespace std;
using Bytes=vector<unsigned char>;
void check(bool ok,const char *why="unsupported native object feature") {
    if(!ok) throw runtime_error(why);
}
size_t align_up(size_t n,size_t a) { return (n+a-1)&~(a-1); }
size_t space(Bytes &b,size_t n,size_t a=1) {
    size_t off=align_up(b.size(),a);
    check(off<=OC_MAX && n<=OC_MAX-off,"image exceeds budget");
    b.resize(off+n); return off;
}
template<class T> void put(Bytes &b,size_t i,T v) {
    check(i<=b.size() && sizeof v<=b.size()-i,"field outside image");
    memcpy(b.data()+i,&v,sizeof v);
}
template<class T> size_t add(Bytes &b,T v) {
    auto i=space(b,sizeof v); put(b,i,v); return i;
}
uint32_t str(Bytes &b,const char *s) {
    auto n=strlen(s)+1,i=space(b,n); memcpy(b.data()+i,s,n); return i;
}
void save(const char *path,Bytes &b,bool exec) {
    OcError e{};
    if(oc_write_mode(path,b.data(),b.size(),exec?0700:0644,&e)) throw runtime_error(e.text);
}
void dynamic_image(const OcObject &o,const char *entry,const char *path,int count,char **needed) {
    check(o.machine==EM_X86_64,"dynamic output requires AMD64");
    bool pie=strcmp(entry,"-");
    Bytes b,strings(1),names(1);
    space(b,sizeof(Elf64_Ehdr)+6*sizeof(Elf64_Phdr));
    vector<Elf64_Shdr> sh(1);
    auto section=[&](const char *name,uint32_t type,size_t flags,size_t size,size_t align,size_t ent=0) {
        Elf64_Shdr h{}; h.sh_name=str(names,name); h.sh_type=type; h.sh_flags=flags;
        h.sh_size=size; h.sh_addralign=align; h.sh_entsize=ent;
        h.sh_offset=space(b,size,align); h.sh_addr=h.sh_offset;
        sh.push_back(h); return h.sh_addr;
    };
    vector<size_t> addr(o.ns),idx(o.ns),dyn(o.ny),got(o.ny),plt(o.ny);
    auto copy_sections=[&](bool writable) {
        for(size_t i=0;i<o.ns;i++) {
            auto &s=o.sec[i];
            if(!(s.flags&SHF_ALLOC) || bool(s.flags&SHF_WRITE)!=writable) continue;
            check(!(s.flags&SHF_TLS) && !(writable && (s.flags&SHF_EXECINSTR)) && s.align<=4096);
            idx[i]=sh.size();
            addr[i]=section(s.name,s.type==SHT_NOBITS?SHT_PROGBITS:s.type,s.flags,s.size,s.align,s.entsize);
            if(s.b.n) memcpy(b.data()+addr[i],s.b.p,s.b.n);
        }
    };
    size_t interp=0;
    const char loader[]="/lib64/ld-linux-x86-64.so.2";
    if(pie) { interp=section(".interp",1,2,sizeof loader,1); memcpy(b.data()+interp,loader,sizeof loader); }
    copy_sections(false);
    vector<Elf64_Dyn> tags;
    auto tag=[&](int t,uint64_t v){ Elf64_Dyn d{}; d.d_tag=t; d.d_un.d_val=v; tags.push_back(d); };
    for(int i=0;i<count;i++) tag(DT_NEEDED,str(strings,needed[i]));
    size_t ng=0,np=0;
    for(size_t i=0;i<o.nr;i++) {
        auto r=o.rel[i]; if(!(o.sec[r.section].flags&SHF_ALLOC)||!r.type) continue;
        check(r.symbol<o.ny);
        auto k=r.symbol;
        if(r.type==R_X86_64_PLT32 && o.sym[k].section==OC_UNDEF && !plt[k]) plt[k]=++np;
        if((plt[k] || r.type==R_X86_64_GOTPCREL || r.type==R_X86_64_GOTPCRELX ||
            r.type==R_X86_64_REX_GOTPCRELX) && !got[k]) got[k]=++ng;
    }
    auto stubs=section(".plt",1,6,np*8,8);
    size_t rw=space(b,0,4096);
    copy_sections(true);
    auto table=section(".got",1,3,ng*8,8);
    vector<Elf64_Sym> symbols(1);
    vector<Elf64_Rela> rel;
    uint64_t start=0;
    for(size_t i=0;i<o.ny;i++) {
        auto s=o.sym[i]; check(s.section!=OC_COMMON,"compile with -fno-common");
        if(s.section<o.ns && !idx[s.section]) continue;
        if(ELF64_ST_BIND(s.info)==STB_LOCAL || !*s.name) continue;
        Elf64_Sym x{}; x.st_name=str(strings,s.name); x.st_info=s.info; x.st_other=s.vis;
        x.st_size=s.size;
        if(s.section<o.ns) {
            check(idx[s.section]<SHN_LORESERVE);
            x.st_shndx=idx[s.section]; x.st_value=addr[s.section]+s.value;
            if(pie && !strcmp(entry,s.name) && (o.sec[s.section].flags&SHF_EXECINSTR) && s.value<o.sec[s.section].size) start=x.st_value;
        } else if(s.section==OC_ABS) { x.st_shndx=SHN_ABS; x.st_value=s.value; }
        dyn[i]=symbols.size(); symbols.push_back(x);
    }
    check(!pie || start,"missing executable entry");
    auto relocate=[&](size_t site,size_t k,int64_t a,bool slot) {
        auto s=o.sym[k]; Elf64_Rela r{}; r.r_offset=site;
        if(s.section==OC_UNDEF || (dyn[k] && !s.vis && !pie)) {
            check(dyn[k]); r.r_info=ELF64_R_INFO(dyn[k],slot?R_X86_64_GLOB_DAT:R_X86_64_64); r.r_addend=a;
        } else if(s.section==OC_ABS) { put(b,site,s.value+a); return; }
        else { check(s.section<o.ns && idx[s.section]); r.r_info=R_X86_64_RELATIVE; r.r_addend=addr[s.section]+s.value+a; }
        rel.push_back(r);
    };
    for(size_t k=0;k<o.ny;k++) if(got[k]) {
        got[k]=table+8*(got[k]-1); relocate(got[k],k,0,true);
        if(plt[k]) {
            plt[k]=stubs+8*(plt[k]-1); put(b,plt[k],uint16_t(0x25ff));
            put(b,plt[k]+2,uint32_t(got[k]-plt[k]-6));
        }
    }
    for(size_t i=0;i<o.nr;i++) {
        auto r=o.rel[i]; if(!idx[r.section] || !r.type) continue;
        auto k=r.symbol; auto s=o.sym[k]; auto p=addr[r.section]+r.offset;
        if(r.type==R_X86_64_64) { check(p>=rw,"text relocation"); relocate(p,k,r.addend,false); continue; }
        uint64_t target;
        if(r.type==R_X86_64_PLT32 && plt[k]) target=plt[k];
        else if(r.type==R_X86_64_GOTPCREL || r.type==R_X86_64_GOTPCRELX || r.type==R_X86_64_REX_GOTPCRELX) target=got[k];
        else {
            check((r.type==R_X86_64_PC32 || r.type==R_X86_64_PLT32) && s.section<o.ns && idx[s.section],"unsupported dynamic relocation");
            target=addr[s.section]+s.value;
        }
        OcError e{}; if(oc_fix(b.data()+p,b.size()-p,R_X86_64_PC32,target,r.addend,p,&e)) throw runtime_error(e.text);
    }
    size_t sy=sh.size();
    tag(DT_SYMTAB,section(".dynsym",SHT_DYNSYM,2,symbols.size()*24,8,24));
    sh.back().sh_link=sy+1; sh.back().sh_info=1;
    memcpy(b.data()+sh.back().sh_offset,symbols.data(),symbols.size()*24); tag(DT_SYMENT,24);
    tag(DT_STRTAB,section(".dynstr",SHT_STRTAB,2,strings.size(),1));
    memcpy(b.data()+sh.back().sh_offset,strings.data(),strings.size()); tag(DT_STRSZ,strings.size());
    auto hash=section(".hash",SHT_HASH,2,(3+symbols.size())*4,4,4); sh.back().sh_link=sy;
    put(b,hash,1u); put(b,hash+4,uint32_t(symbols.size()));
    for(unsigned i=1;i<symbols.size();i++) put(b,hash+4*(i==1?2:i+2),i);
    tag(DT_HASH,hash);
    if(rel.size()) {
        auto off=section(".rela.dyn",SHT_RELA,2,rel.size()*24,8,24); sh.back().sh_link=sy;
        memcpy(b.data()+off,rel.data(),rel.size()*24); tag(DT_RELA,off); tag(DT_RELASZ,rel.size()*24); tag(DT_RELAENT,24);
    }
    for(auto h:sh) if(h.sh_type==SHT_INIT_ARRAY || h.sh_type==SHT_FINI_ARRAY) {
        bool init=h.sh_type==SHT_INIT_ARRAY;
        tag(init?DT_INIT_ARRAY:DT_FINI_ARRAY,h.sh_addr); tag(init?DT_INIT_ARRAYSZ:DT_FINI_ARRAYSZ,h.sh_size);
    }
    if(pie) tag(DT_FLAGS_1,DF_1_PIE);
    tag(DT_NULL,0);
    auto dt=section(".dynamic",SHT_DYNAMIC,3,tags.size()*16,8,16); sh.back().sh_link=sy+1;
    memcpy(b.data()+dt,tags.data(),tags.size()*16);
    size_t end=b.size();
    Elf64_Shdr last{}; last.sh_name=str(names,".shstrtab"); last.sh_type=SHT_STRTAB; last.sh_addralign=1;
    last.sh_size=names.size(); last.sh_offset=space(b,names.size()); memcpy(b.data()+last.sh_offset,names.data(),names.size()); sh.push_back(last);
    check(sh.size()<SHN_LORESERVE);
    Elf64_Ehdr h{}; memcpy(h.e_ident,"\177ELF\2\1\1",7); h.e_type=ET_DYN; h.e_machine=62; h.e_version=1;
    h.e_entry=start; h.e_ehsize=64; h.e_phoff=64; h.e_phentsize=56; h.e_shentsize=64;
    h.e_shoff=space(b,0,8); h.e_shnum=sh.size(); h.e_shstrndx=sh.size()-1;
    for(auto x:sh) add(b,x);
    auto ph=[&](unsigned t,unsigned flags,size_t off,size_t n,size_t a) {
        put(b,64+56*h.e_phnum++,Elf64_Phdr{t,flags,off,off,off,n,n,a});
    };
    if(pie) ph(PT_PHDR,4,64,6*56,8);
    if(pie) ph(PT_INTERP,4,interp,sizeof loader,1);
    ph(PT_LOAD,5,0,rw,4096); ph(PT_LOAD,6,rw,end-rw,4096); ph(PT_DYNAMIC,6,dt,tags.size()*16,8);
    ph(PT_GNU_STACK,6,0,0,16); put(b,0,h); save(path,b,pie);
}
}
extern "C" int oc_dynamic(const char *out,const char *entry,int n,char **args,OcError *e) {
    int m=0; while(m<n && strcmp(args[m],"--")) m++;
    OcObject o{};
    if(oc_combine(&o,args,m,strcmp(entry,"-")?entry:nullptr,e)) return -1;
    int rc=0;
    try { dynamic_image(o,entry,out,m<n?n-m-1:0,args+std::min(m+1,n)); }
    catch(const std::exception &x) { rc=oc_error(e,"%s",x.what()); }
    oc_free(&o); return rc;
}

namespace {
// Package caller-supplied target machine code as one exported text symbol.
void text_object(const string &format,const char *name,const OcBytes &code,const char *out) {
    check(code.n && *name,"empty code or symbol");
    Bytes b;
    if(format=="coff64") {
        space(b,60); put(b,0,uint16_t(0x8664)); put(b,2,uint16_t(1));
        put(b,8,uint32_t(60+code.n)); put(b,12,1u);
        memcpy(b.data()+20,".text",5); put(b,36,uint32_t(code.n)); put(b,40,60u);
        put(b,56,0x60500020u);
        size_t pos=space(b,code.n); memcpy(b.data()+pos,code.p,code.n);
        auto sym=space(b,18);
        if(strlen(name)<=8) { memcpy(b.data()+sym,name,strlen(name)); add(b,4u); }
        else { put(b,sym+4,4u); add(b,uint32_t(5+strlen(name))); str(b,name); }
        put(b,sym+12,uint16_t(1)); put(b,sym+14,uint16_t(32)); b[sym+16]=2;
    } else if(format=="macho64") {
        // mach_header_64, LC_SEGMENT_64 with one section, LC_SYMTAB.
        space(b,208); put(b,0,0xfeedfacfu); put(b,4,0x01000007u); put(b,8,3u);
        put(b,12,1u); put(b,16,2u); put(b,20,176u);
        put(b,32,0x19u); put(b,36,152u); put(b,64,uint64_t(code.n));
        put(b,72,uint64_t(208)); put(b,80,uint64_t(code.n));
        put(b,88,7u); put(b,92,7u); put(b,96,1u);
        memcpy(b.data()+104,"__text",6); memcpy(b.data()+120,"__TEXT",6);
        put(b,144,uint64_t(code.n)); put(b,152,208u); put(b,156,4u); put(b,168,0x80000400u);
        put(b,184,2u); put(b,188,24u);
        auto pos=space(b,code.n); memcpy(b.data()+pos,code.p,code.n);
        auto sym=space(b,16,8); put(b,192,uint32_t(sym)); put(b,196,1u);
        put(b,sym,1u); b[sym+4]=15; b[sym+5]=1;
        put(b,200,uint32_t(b.size())); space(b,1); str(b,name); space(b,0,8);
        put(b,204,uint32_t(b.size()-sym-16));
    } else {
        check(format=="elf32","expected elf32, macho64 or coff64");
        Elf32_Ehdr h{}; memcpy(h.e_ident,"\177ELF\1\1\1",7);
        h.e_machine=EM_386; h.e_type=ET_REL; h.e_version=1; h.e_ehsize=sizeof h;
        h.e_shnum=5; h.e_shentsize=sizeof(Elf32_Shdr); h.e_shstrndx=4;
        space(b,sizeof h); Elf32_Shdr sh[5]{};
        Bytes names(1);
        auto header=[&](int i,const char *n,unsigned t,size_t len,unsigned a) {
            sh[i].sh_name=str(names,n); sh[i].sh_type=t; sh[i].sh_size=len;
            sh[i].sh_offset=space(b,len,a); sh[i].sh_addralign=a;
        };
        header(1,".text",1,code.n,16); sh[1].sh_flags=6;
        memcpy(b.data()+sh[1].sh_offset,code.p,code.n);
        header(2,".symtab",2,32,4); sh[2].sh_link=3; sh[2].sh_info=1; sh[2].sh_entsize=16;
        Elf32_Sym x{}; x.st_name=1; x.st_size=code.n; x.st_info=18; x.st_shndx=1;
        put(b,sh[2].sh_offset+16,x);
        header(3,".strtab",3,strlen(name)+2,1); strcpy((char*)b.data()+sh[3].sh_offset+1,name);
        header(4,".shstrtab",3,names.size()+10,1); memcpy(b.data()+sh[4].sh_offset,names.data(),names.size());
        h.e_shoff=space(b,0,4); for(auto s:sh) add(b,s);
        put(b,0,h);
    }
    save(out,b,false);
}
}
extern "C" int oc_text_object(const char *format,const char *name,const char *file,const char *out,OcError *e) {
    OcBytes code{}; int rc=oc_read(file,&code,e);
    if(!rc) try { text_object(format,name,code,out); }
    catch(const std::exception &x) { rc=oc_error(e,"%s",x.what()); }
    free(code.p); return rc;
}
