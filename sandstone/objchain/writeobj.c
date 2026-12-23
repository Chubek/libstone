#include "objchain.h"
#include <stdlib.h>
#include <string.h>

static int str(OcBytes *b,const char *s,uint32_t *off,OcError *e) {
    if(!*s) { *off=0; return 0; }
    *off=(uint32_t)b->n; return oc_add(b,s,strlen(s)+1,e);
}
static int payload(OcBytes *out,Elf64_Shdr *s,const OcBytes *data,OcError *e) {
    /* NOBITS occupies no file space, even when its conceptual offset is
       highly aligned.  Do not grow the file just to represent that offset. */
    if(s->sh_type==SHT_NOBITS) {
        s->sh_offset=(out->n+s->sh_addralign-1)&~(s->sh_addralign-1);
        return 0;
    }
    if(oc_pad(out,s->sh_addralign,e)) return -1;
    s->sh_offset=out->n;
    s->sh_size=data->n; return oc_add(out,data->p,data->n,e);
}
int oc_elf_write(const char *path,const OcObject *o,OcError *e) {
    const uint16_t one=1;
    if(!*(const unsigned char *)&one) return oc_error(e,"little-endian host required");
    if(oc_check(o,e)) return -1;
    if(o->ns >= (SHN_LORESERVE-4u)/2u) return oc_error(e,"too many sections");
    size_t max=2*o->ns+4, n=o->ns+1;
    Elf64_Shdr *hdr=calloc(max,sizeof *hdr); OcBytes *groups=calloc(o->ns+1,sizeof *groups);
    uint32_t *ids=calloc(o->ny+1,sizeof *ids);
    OcBytes out={0},shstr={0},symtab={0},strtab={0};
    int rc=-1;
    if(!hdr || !groups || !ids) { oc_error(e,"out of memory"); goto done; }
    Elf64_Ehdr eh={0}; Elf64_Sym zero={0};
    if(oc_add(&out,&eh,sizeof eh,e) || oc_add(&shstr,NULL,1,e) ||
       oc_add(&strtab,NULL,1,e) || oc_add(&symtab,&zero,sizeof zero,e)) goto done;
    for(size_t i=0;i<o->ns;++i) {
        const OcSection *s=o->sec+i; Elf64_Shdr *h=hdr+i+1;
        if(!oc_target_section(o->machine,s->type)) {
            oc_error(e,"object writer does not support section type %u",s->type); goto done;
        }
        if(s->flags&(SHF_GROUP|SHF_LINK_ORDER|SHF_INFO_LINK|SHF_COMPRESSED)) {
            oc_error(e,"unsupported section flags in %s",s->name); goto done;
        }
        h->sh_type=s->type; h->sh_flags=s->flags; h->sh_addralign=s->align;
        h->sh_size=s->size; h->sh_entsize=s->entsize;
        if(str(&shstr,s->name,&h->sh_name,e) || payload(&out,h,&s->b,e)) goto done;
    }
    uint32_t first=1;
    for(int pass=0;pass<2;++pass) {
        for(size_t i=0;i<o->ny;++i) {
            const OcSymbol *s=o->sym+i;
            if((ELF64_ST_BIND(s->info)!=STB_LOCAL)!=pass) continue;
            Elf64_Sym x={.st_info=s->info,.st_other=s->vis,.st_value=s->value,.st_size=s->size};
            x.st_shndx=s->section==OC_UNDEF?SHN_UNDEF:s->section==OC_ABS?SHN_ABS:s->section==OC_COMMON?SHN_COMMON:(uint16_t)(s->section+1);
            if(str(&strtab,s->name,&x.st_name,e)) goto done;
            ids[i]=(uint32_t)(symtab.n/sizeof x);
            if(oc_add(&symtab,&x,sizeof x,e)) goto done;
        }
        if(!pass) first=(uint32_t)(symtab.n/sizeof(Elf64_Sym));
    }
    for(size_t i=0;i<o->nr;++i) {
        OcReloc r=o->rel[i];
        uint32_t symbol=r.symbol==OC_UNDEF?0:ids[r.symbol];
        Elf64_Rela x={.r_offset=r.offset,.r_info=ELF64_R_INFO(symbol,r.type),.r_addend=r.addend};
        if(oc_add(groups+r.section,&x,sizeof x,e)) goto done;
    }
    size_t rel_start=n;
    for(size_t i=0;i<o->ns;++i) if(groups[i].n) {
        Elf64_Shdr *h=hdr+n++; const char *s=o->sec[i].name;
        h->sh_name=(uint32_t)shstr.n; h->sh_type=SHT_RELA; h->sh_flags=SHF_INFO_LINK;
        h->sh_info=(uint32_t)(i+1); h->sh_addralign=8; h->sh_entsize=sizeof(Elf64_Rela);
        if(oc_add(&shstr,".rela",5,e) || oc_add(&shstr,s,strlen(s)+1,e) ||
           payload(&out,h,groups+i,e)) goto done;
    }
    size_t symidx=n++, stridx=n++, namesidx=n++;
    for(size_t i=rel_start;i<symidx;++i) hdr[i].sh_link=(uint32_t)symidx;
    hdr[symidx]=(Elf64_Shdr){.sh_type=SHT_SYMTAB,.sh_link=(uint32_t)stridx,
        .sh_info=first,.sh_addralign=8,.sh_entsize=sizeof(Elf64_Sym)};
    hdr[stridx]=(Elf64_Shdr){.sh_type=SHT_STRTAB,.sh_addralign=1};
    hdr[namesidx]=hdr[stridx];
    if(str(&shstr,".symtab",&hdr[symidx].sh_name,e) ||
       str(&shstr,".strtab",&hdr[stridx].sh_name,e) ||
       str(&shstr,".shstrtab",&hdr[namesidx].sh_name,e) ||
       payload(&out,hdr+symidx,&symtab,e) || payload(&out,hdr+stridx,&strtab,e) ||
       payload(&out,hdr+namesidx,&shstr,e) || oc_pad(&out,8,e)) goto done;
    memcpy(eh.e_ident,ELFMAG,SELFMAG); eh.e_ident[EI_CLASS]=ELFCLASS64;
    eh.e_ident[EI_DATA]=ELFDATA2LSB; eh.e_ident[EI_VERSION]=EV_CURRENT;
    eh.e_type=ET_REL; eh.e_machine=o->machine?o->machine:EM_X86_64; eh.e_version=EV_CURRENT;
    eh.e_flags=o->elf_flags;
    eh.e_ehsize=sizeof eh; eh.e_shentsize=sizeof *hdr; eh.e_shoff=out.n;
    eh.e_shnum=(uint16_t)n; eh.e_shstrndx=(uint16_t)namesidx;
    if(oc_add(&out,hdr,n*sizeof *hdr,e)) goto done;
    memcpy(out.p,&eh,sizeof eh);
    rc=oc_write(path,out.p,out.n,e);
done:
    if(groups) for(size_t i=0;i<o->ns;++i) free(groups[i].p);
    free(groups); free(hdr); free(ids); free(out.p); free(shstr.p); free(symtab.p); free(strtab.p);
    return rc;
}
