#include "objchain.h"
#include <stdlib.h>
#include <string.h>

#define PAGE 4096u
#define BASE UINT64_C(0x400000)
#ifndef SHF_GNU_RETAIN
#define SHF_GNU_RETAIN (1u << 21)
#endif
typedef struct { uint64_t address, offset; unsigned present; } Place;
static unsigned class_of(const OcSection *s) {
    if(s->flags&SHF_EXECINSTR) return 0;
    if(s->flags&SHF_WRITE) return 2;
    return 1;
}
int oc_static(const char *path,const char *entry,const char *const *inputs,size_t n,OcError *e) {
    OcObject o={0}; OcBytes out={0}; Place *map=NULL; int rc=-1;
    Elf64_Ehdr h={0}; Elf64_Phdr ph[4]={{0}};
    if(oc_combine(&o,inputs,n,entry,e)) goto end;
    if(o.machine!=EM_X86_64) {
        oc_error(e,"native static linking is only supported for elf64-x86-64"); goto end;
    }
    map=calloc(o.ns+1,sizeof *map);
    if(!map) { oc_error(e,"out of memory"); goto end; }
    uint64_t base=BASE, alignments[3]={PAGE,PAGE,PAGE};
    for(size_t j=0;j<o.ns;++j) {
        const OcSection *s=o.sec+j;
        if(!strcmp(s->name,".note.GNU-stack") && (s->flags&SHF_EXECINSTR)) {
            oc_error(e,"executable stack requested"); goto end;
        }
        if(!(s->flags&SHF_ALLOC)) continue;
        if((s->flags&~(uint64_t)(SHF_ALLOC|SHF_WRITE|SHF_EXECINSTR|SHF_MERGE|SHF_STRINGS|SHF_GNU_RETAIN)) ||
           ((s->flags&SHF_WRITE) && (s->flags&SHF_EXECINSTR)) ||
           (s->type!=SHT_PROGBITS && s->type!=SHT_NOBITS &&
            s->type!=SHT_NOTE && s->type!=SHT_X86_64_UNWIND) ||
           (s->type==SHT_NOBITS && class_of(s)!=2)) {
            oc_error(e,"unsupported live section for native static link: %s",s->name); goto end;
        }
        unsigned group=class_of(s);
        if(s->align>alignments[group]) alignments[group]=s->align;
        if(s->align>base) base=s->align;
    }
    if(oc_add(&out,NULL,sizeof h+sizeof ph,e)) goto end;
    size_t np=0;
    for(unsigned group=0;group<3;++group) {
        if(oc_pad(&out,PAGE,e)) goto end;
        size_t start=group==0?0:out.n;
        int found=0;
        for(size_t j=0;j<o.ns;++j) {
            OcSection *s=o.sec+j;
            if(!(s->flags&SHF_ALLOC) || class_of(s)!=group || s->type==SHT_NOBITS)
                continue;
            if(oc_pad(&out,s->align,e)) goto end;
            map[j]=(Place){base+out.n,out.n,1};
            if(oc_add(&out,s->b.p,s->b.n,e)) goto end;
            if(s->size) found=1;
        }
        uint64_t endmem=out.n;
        for(size_t j=0;j<o.ns;++j) {
            OcSection *s=o.sec+j;
            if(!(s->flags&SHF_ALLOC) || class_of(s)!=group || s->type!=SHT_NOBITS)
                continue;
            endmem=(endmem+s->align-1)&~(s->align-1);
            if(endmem>OC_MAX || s->size>OC_MAX-endmem) {
                oc_error(e,"static image exceeds memory limit"); goto end;
            }
            map[j]=(Place){base+endmem,endmem,1}; endmem+=s->size;
            if(s->size) found=1;
        }
        if(found || group==0) ph[np++]=(Elf64_Phdr){.p_type=PT_LOAD,
            .p_flags=PF_R|(group==0?PF_X:group==2?PF_W:0),
            .p_offset=start,.p_vaddr=base+start,.p_paddr=base+start,
            .p_filesz=out.n-start,.p_memsz=endmem-start,.p_align=alignments[group]};
    }
    ph[np++]=(Elf64_Phdr){.p_type=PT_GNU_STACK,.p_flags=PF_R|PF_W,.p_align=16};
    for(size_t j=0;j<o.ny;++j) {
        OcSymbol *s=o.sym+j;
        if(strcmp(s->name,entry) || ELF64_ST_BIND(s->info)==STB_LOCAL || s->section>=o.ns) continue;
        if(map[s->section].present && (o.sec[s->section].flags&SHF_EXECINSTR) &&
           s->value<o.sec[s->section].size)
            h.e_entry=map[s->section].address+s->value;
    }
    if(!h.e_entry) { oc_error(e,"missing executable entry symbol: %s",entry); goto end; }
    for(size_t j=0;j<o.nr;++j) {
        const OcReloc *r=o.rel+j;
        if(!map[r->section].present || r->type==R_X86_64_NONE) continue;
        uint64_t val=0;
        if (r->symbol != OC_UNDEF) {
            const OcSymbol *s = o.sym + r->symbol;
            if (s->section == OC_ABS) val = s->value;
            else if (s->section < o.ns && map[s->section].present)
                val = map[s->section].address + s->value;
            else if (s->section != OC_UNDEF || ELF64_ST_BIND(s->info) != STB_WEAK) {
                oc_error(e,"unresolved static reference: %s",s->name); goto end;
            }
        }
        OcSection *src=o.sec+r->section;
        size_t available=(size_t)(src->size-r->offset);
        if(src->type==SHT_NOBITS || !oc_range(out.n,map[r->section].offset+r->offset,available)) {
            oc_error(e,"static relocation points outside file data"); goto end;
        }
        if(oc_fix(out.p+map[r->section].offset+r->offset,available,r->type,val,
                  r->addend,map[r->section].address+r->offset,e)) goto end;
    }
    memcpy(h.e_ident,ELFMAG,SELFMAG); h.e_ident[EI_CLASS]=ELFCLASS64;
    h.e_ident[EI_DATA]=ELFDATA2LSB; h.e_ident[EI_VERSION]=EV_CURRENT;
    h.e_type=ET_EXEC; h.e_machine=EM_X86_64; h.e_version=EV_CURRENT;
    h.e_flags=o.elf_flags;
    h.e_ehsize=sizeof h; h.e_phoff=sizeof h; h.e_phentsize=sizeof *ph; h.e_phnum=(uint16_t)np;
    memcpy(out.p,&h,sizeof h); memcpy(out.p+sizeof h,ph,np*sizeof *ph);
    rc=oc_write_mode(path,out.p,out.n,0700,e);
end: free(map); free(out.p); oc_free(&o); return rc;
}
