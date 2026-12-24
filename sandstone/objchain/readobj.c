#include "objchain.h"
#include "inspect_elf.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/* LLVM's address-significance table is an optional identical-code-folding
 * hint. Dropping it is conservative and avoids retaining stale symbol IDs. */
#define OC_SHT_LLVM_ADDRSIG UINT32_C(0x6fff4c03)

static const char *name_at(const OcBytes *b,Elf64_Shdr s,uint32_t off) {
    if(s.sh_type!=SHT_STRTAB || !oc_range(b->n,s.sh_offset,s.sh_size) || off>=s.sh_size) return NULL;
    const char *p=(const char *)b->p+s.sh_offset+off;
    return memchr(p,0,(size_t)(s.sh_size-off))?p:NULL;
}
int oc_elf_require_export(const char *path,const char *name,OcError *e) {
    OcBytes b={0}; ObjChainElf64 view; int rc=-1;
    if(oc_read(path,&b,e)) goto done;
    if(objchain_elf64_open(&view,b.p,b.n,NULL) || view.header.e_type!=ET_DYN) goto malformed;
    for(size_t i=1;i<view.header.e_shnum;++i) {
        Elf64_Shdr table;
        if(objchain_elf64_section(&view,i,&table)) goto malformed;
        if(table.sh_type!=SHT_DYNSYM) continue;
        for(size_t j=0;j<table.sh_size/sizeof(Elf64_Sym);++j) {
            Elf64_Sym symbol;
            const char *candidate;
            if(objchain_elf64_symbol(&view,i,j,&symbol,&candidate)) goto malformed;
            unsigned binding=ELF64_ST_BIND(symbol.st_info);
            unsigned visibility=ELF64_ST_VISIBILITY(symbol.st_other);
            if(ELF64_ST_TYPE(symbol.st_info)!=STT_FUNC || (binding!=STB_GLOBAL && binding!=STB_WEAK) ||
               (visibility!=STV_DEFAULT && visibility!=STV_PROTECTED) ||
               !symbol.st_shndx || symbol.st_shndx>=view.header.e_shnum ||
               strcmp(candidate,name)) continue;
            Elf64_Shdr definition;
            if(objchain_elf64_section(&view,symbol.st_shndx,&definition)) goto malformed;
            if(definition.sh_flags&SHF_EXECINSTR) {
                rc=0; goto done;
            }
        }
    }
    oc_error(e,"%s: %s is not an exported function",path,name); goto done;
 malformed: oc_error(e,"%s: malformed or unsupported ELF64 shared object",path);
 done: free(b.p); return rc;
}

int oc_elf_read(const char *path,OcObject *o,OcError *e) {
    OcBytes bytes={0};
    int rc=oc_read(path,&bytes,e);
    if(!rc) rc=oc_elf_read_bytes(path,&bytes,o,e);
    free(bytes.p);
    return rc;
}

int oc_elf_read_bytes(const char *path,const OcBytes *bytes,OcObject *o,OcError *e) {
    OcBytes b=*bytes; ObjChainElf64 view; Elf64_Shdr *sh=NULL;
    uint32_t *map=NULL,*syms=NULL; size_t sym=0,nsyms=0;
    int rc=-1; OcObject tmp={0};
    if(objchain_elf64_open(&view,b.p,b.n,NULL) || view.header.e_type!=ET_REL ||
       !view.header.e_shstrndx) goto format;
    Elf64_Ehdr h=view.header;
    tmp.machine=h.e_machine;
    tmp.elf_flags=h.e_flags;
    sh=malloc(h.e_shnum*sizeof *sh); map=malloc(h.e_shnum*sizeof *map);
    if(!sh || !map) goto oom;
    memcpy(sh,b.p+h.e_shoff,h.e_shnum*sizeof *sh);
    {
        static const Elf64_Shdr zero={0};
        if(memcmp(&sh[0],&zero,sizeof zero) || sh[h.e_shstrndx].sh_type!=SHT_STRTAB) goto format;
    }
    for(size_t i=0;i<h.e_shnum;++i) map[i]=OC_UNDEF;
    for(size_t i=1;i<h.e_shnum;++i) {
        Elf64_Shdr s=sh[i];
        if(s.sh_size>OC_MAX || (s.sh_type!=SHT_NOBITS && !oc_range(b.n,s.sh_offset,s.sh_size))) goto format;
        if(!name_at(&b,sh[h.e_shstrndx],s.sh_name) ||
           (s.sh_addralign && !oc_alignment(s.sh_addralign))) goto format;
        if(s.sh_type==SHT_STRTAB) {
            if(s.sh_flags || s.sh_link || s.sh_info || s.sh_entsize || !s.sh_size ||
               b.p[s.sh_offset] || b.p[s.sh_offset+s.sh_size-1]) goto format;
        }
        if(s.sh_type==SHT_SYMTAB && (s.sh_flags || s.sh_info==0)) goto format;
        if(s.sh_type==SHT_RELA && (s.sh_flags&~(uint64_t)SHF_INFO_LINK)) goto format;
        if(s.sh_type==SHT_SYMTAB) { if(sym) goto format; sym=i; continue; }
        if(s.sh_type==SHT_STRTAB || s.sh_type==SHT_RELA) continue;
        if(s.sh_type==OC_SHT_LLVM_ADDRSIG) {
            if((s.sh_flags & ~(uint64_t)SHF_EXCLUDE) || s.sh_info || s.sh_entsize ||
               (s.sh_link && (s.sh_link>=h.e_shnum || sh[s.sh_link].sh_type!=SHT_SYMTAB)))
                goto format;
            continue;
        }
        /* Fixed-size PROGBITS records need not be mergeable. Linux objtool,
         * for example, emits .static_call_sites with its record size set. */
        int fixed_progbits=s.sh_type==SHT_PROGBITS && s.sh_entsize &&
                           !(s.sh_size%s.sh_entsize);
        if(!oc_target_section(tmp.machine,s.sh_type) || s.sh_link || s.sh_info ||
           (s.sh_flags&(SHF_GROUP|SHF_LINK_ORDER|SHF_INFO_LINK)) ||
           (s.sh_entsize && !(s.sh_flags&SHF_MERGE) && s.sh_type!=SHT_INIT_ARRAY &&
             s.sh_type!=SHT_FINI_ARRAY && s.sh_type!=SHT_PREINIT_ARRAY && !fixed_progbits))
            { oc_error(e,"%s: unsupported section %zu (type %u)",path,i,s.sh_type); goto end; }
        const char *n=name_at(&b,sh[h.e_shstrndx],s.sh_name);
        if(!n) goto format;
        if(!strncmp(n,".gnu.lto_",9) || !strncmp(n,".gnu.offload_lto_",17)) {
            oc_error(e,"%s: LTO input requires an explicit compiler plugin",path); goto end;
        }
        if(s.sh_flags&SHF_COMPRESSED) {
            Elf64_Chdr ch; unsigned char *data=NULL; uLongf len;
            if(s.sh_type==SHT_NOBITS || (s.sh_flags&SHF_ALLOC) || s.sh_size<sizeof ch) goto format;
            memcpy(&ch,b.p+s.sh_offset,sizeof ch);
            if(ch.ch_type!=ELFCOMPRESS_ZLIB || ch.ch_reserved ||
               ch.ch_size>OC_MAX-tmp.contents_total ||
               (ch.ch_addralign && !oc_alignment(ch.ch_addralign))) goto format;
            len=(uLongf)ch.ch_size;
            data=malloc(len?len:1); if(!data) goto oom;
            int zr=uncompress(data,&len,b.p+s.sh_offset+sizeof ch,(uLong)(s.sh_size-sizeof ch));
            if(zr!=Z_OK || len!=ch.ch_size) { free(data); goto format; }
            int failed=oc_section(&tmp,n,s.sh_type,s.sh_flags&~(uint64_t)SHF_COMPRESSED,
                                  ch.ch_addralign?ch.ch_addralign:1,&map[i],e) ||
                       oc_contents(&tmp,map[i],data,(size_t)len,e);
            free(data);
            if(failed) goto end;
        } else if(oc_section(&tmp,n,s.sh_type,s.sh_flags,s.sh_addralign?s.sh_addralign:1,&map[i],e) ||
                  oc_contents(&tmp,map[i],s.sh_type==SHT_NOBITS?NULL:b.p+s.sh_offset,(size_t)s.sh_size,e)) goto end;
        tmp.sec[map[i]].entsize=s.sh_entsize;
    }
    if(sym) {
        Elf64_Shdr s=sh[sym];
        if(s.sh_link>=h.e_shnum || s.sh_entsize!=sizeof(Elf64_Sym) ||
           s.sh_size%sizeof(Elf64_Sym) || !s.sh_size || sh[s.sh_link].sh_type!=SHT_STRTAB) goto format;
        nsyms=(size_t)(s.sh_size/sizeof(Elf64_Sym));
        if(s.sh_info>nsyms) goto format;
        syms=malloc(nsyms*sizeof *syms); if(!syms) goto oom;
        for(size_t j=0;j<nsyms;++j) {
            Elf64_Sym x; memcpy(&x,b.p+s.sh_offset+j*sizeof x,sizeof x);
            const char *name=name_at(&b,sh[s.sh_link],x.st_name);
            if(!name || x.st_other>3 ||
               ((ELF64_ST_BIND(x.st_info)==STB_LOCAL)!=(j<s.sh_info))) goto format;
            uint32_t id=OC_UNDEF;
            if(x.st_shndx==SHN_ABS) id=OC_ABS;
            else if(x.st_shndx==SHN_COMMON) id=OC_COMMON;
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
            if(oc_reloc(&tmp,(OcReloc){map[s.sh_info],syms[k],ELF64_R_TYPE(x.r_info),x.r_offset,x.r_addend},e))
                goto end;
        }
    }
    if(oc_check(&tmp,e)) goto end;
    *o=tmp; tmp=(OcObject){0}; rc=0; goto end;
 format: oc_error(e,"%s: malformed or unsupported little-endian ELF64 relocatable object",path); goto end;
oom: oc_error(e,"out of memory");
end: free(sh); free(map); free(syms); oc_free(&tmp); return rc;
}
