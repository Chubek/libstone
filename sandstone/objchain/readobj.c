#include "objchain.h"
#include <stdlib.h>
#include <string.h>

static int host_le(void) { const uint16_t x=1; return *(const unsigned char *)&x; }
static const char *name_at(const OcBytes *b,Elf64_Shdr s,uint32_t off) {
    if(s.sh_type!=SHT_STRTAB || !oc_range(b->n,s.sh_offset,s.sh_size) || off>=s.sh_size) return NULL;
    const char *p=(const char *)b->p+s.sh_offset+off;
    return memchr(p,0,(size_t)(s.sh_size-off))?p:NULL;
}
int oc_elf_read(const char *path,OcObject *o,OcError *e) {
    OcBytes b={0}; Elf64_Ehdr h; Elf64_Shdr *sh=NULL;
    uint32_t *map=NULL,*syms=NULL; size_t sym=0,nsyms=0;
    int rc=-1; OcObject tmp={0};
    if(oc_read(path,&b,e)) goto end;
    if(!host_le() || b.n<sizeof h) goto format;
    memcpy(&h,b.p,sizeof h);
    if(memcmp(h.e_ident,ELFMAG,SELFMAG) || h.e_ident[EI_CLASS]!=ELFCLASS64 ||
       h.e_ident[EI_DATA]!=ELFDATA2LSB || h.e_ident[EI_VERSION]!=EV_CURRENT ||
       h.e_version!=EV_CURRENT || h.e_machine!=EM_X86_64 || h.e_type!=ET_REL ||
       h.e_ehsize!=sizeof h || h.e_shentsize!=sizeof *sh || !h.e_shnum ||
       h.e_shnum>=SHN_LORESERVE || !h.e_shstrndx || h.e_shstrndx>=h.e_shnum || h.e_phnum ||
       !oc_range(b.n,h.e_shoff,(uint64_t)h.e_shnum*sizeof *sh)) goto format;
    sh=malloc(h.e_shnum*sizeof *sh); map=malloc(h.e_shnum*sizeof *map);
    if(!sh || !map) goto oom;
    memcpy(sh,b.p+h.e_shoff,h.e_shnum*sizeof *sh);
    if(sh[0].sh_type!=SHT_NULL || sh[h.e_shstrndx].sh_type!=SHT_STRTAB) goto format;
    for(size_t i=0;i<h.e_shnum;++i) map[i]=OC_UNDEF;
    for(size_t i=1;i<h.e_shnum;++i) {
        Elf64_Shdr s=sh[i];
        if(s.sh_size>OC_MAX || (s.sh_type!=SHT_NOBITS && !oc_range(b.n,s.sh_offset,s.sh_size))) goto format;
        if(s.sh_type==SHT_SYMTAB) { if(sym) goto format; sym=i; continue; }
        if(s.sh_type==SHT_STRTAB || s.sh_type==SHT_RELA) continue;
        if((s.sh_type!=SHT_PROGBITS && s.sh_type!=SHT_NOBITS && s.sh_type!=SHT_NOTE &&
            s.sh_type!=SHT_INIT_ARRAY && s.sh_type!=SHT_FINI_ARRAY && s.sh_type!=SHT_PREINIT_ARRAY &&
            s.sh_type!=SHT_X86_64_UNWIND) || s.sh_link || s.sh_info ||
           (s.sh_flags&(SHF_GROUP|SHF_LINK_ORDER|SHF_INFO_LINK)) ||
           (s.sh_entsize && !(s.sh_flags&SHF_MERGE) && s.sh_type!=SHT_INIT_ARRAY &&
            s.sh_type!=SHT_FINI_ARRAY && s.sh_type!=SHT_PREINIT_ARRAY))
            { oc_error(e,"%s: unsupported section %zu (type %u)",path,i,s.sh_type); goto end; }
        const char *n=name_at(&b,sh[h.e_shstrndx],s.sh_name);
        if(!n) goto format;
        if(oc_section(&tmp,n,s.sh_type,s.sh_flags,s.sh_addralign?s.sh_addralign:1,&map[i],e) ||
           oc_contents(&tmp,map[i],s.sh_type==SHT_NOBITS?NULL:b.p+s.sh_offset,(size_t)s.sh_size,e)) goto end;
        tmp.sec[map[i]].entsize=s.sh_entsize;
    }
    if(sym) {
        Elf64_Shdr s=sh[sym];
        if(s.sh_link>=h.e_shnum || s.sh_entsize!=sizeof(Elf64_Sym) ||
           s.sh_size%sizeof(Elf64_Sym) || !s.sh_size || sh[s.sh_link].sh_type!=SHT_STRTAB) goto format;
        nsyms=(size_t)(s.sh_size/sizeof(Elf64_Sym));
        syms=malloc(nsyms*sizeof *syms); if(!syms) goto oom;
        for(size_t j=0;j<nsyms;++j) {
            Elf64_Sym x; memcpy(&x,b.p+s.sh_offset+j*sizeof x,sizeof x);
            const char *name=name_at(&b,sh[s.sh_link],x.st_name);
            if(!name || x.st_other>3) goto format;
            uint32_t id=OC_UNDEF;
            if(x.st_shndx==SHN_ABS) id=OC_ABS;
            else if(x.st_shndx!=SHN_UNDEF) {
                if(x.st_shndx>=h.e_shnum || map[x.st_shndx]==OC_UNDEF) {
                    oc_error(e,"%s: unsupported symbol section index %u",path,x.st_shndx); goto end;
                }
                id=map[x.st_shndx];
            }
            if(j==0) {
                static const Elf64_Sym zero={0};
                if(memcmp(&x,&zero,sizeof x)) goto format;
                syms[0]=OC_UNDEF; continue;
            }
            if(oc_symbol(&tmp,(OcSymbol){(char *)name,id,x.st_value,x.st_size,x.st_info,x.st_other},&syms[j],e)) goto end;
        }
    }
    for(size_t i=1;i<h.e_shnum;++i) if(sh[i].sh_type==SHT_RELA) {
        Elf64_Shdr s=sh[i];
        if(!sym || s.sh_link!=sym || s.sh_info>=h.e_shnum || map[s.sh_info]==OC_UNDEF ||
           s.sh_entsize!=sizeof(Elf64_Rela) || s.sh_size%sizeof(Elf64_Rela)) goto format;
        for(size_t j=0;j<s.sh_size;j+=sizeof(Elf64_Rela)) {
            Elf64_Rela x; memcpy(&x,b.p+s.sh_offset+j,sizeof x);
            uint64_t k=ELF64_R_SYM(x.r_info);
            if(k>=nsyms) goto format;
            if(!k) {
                if(ELF64_R_TYPE(x.r_info)==R_X86_64_NONE) continue;
                if(syms[0]==OC_UNDEF &&
                   oc_symbol(&tmp,(OcSymbol){"",OC_ABS,0,0,0,0},&syms[0],e)) goto end;
            }
            if(oc_reloc(&tmp,(OcReloc){map[s.sh_info],syms[k],ELF64_R_TYPE(x.r_info),x.r_offset,x.r_addend},e))
                goto end;
        }
    }
    if(oc_check(&tmp,e)) goto end;
    *o=tmp; tmp=(OcObject){0}; rc=0; goto end;
format: oc_error(e,"%s: malformed or unsupported AMD64 ELF64 relocatable object",path); goto end;
oom: oc_error(e,"out of memory");
end: free(b.p); free(sh); free(map); free(syms); oc_free(&tmp); return rc;
}
