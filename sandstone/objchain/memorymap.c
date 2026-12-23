#include "objchain.h"
#include <stdlib.h>
#include <string.h>

#define PAGE 4096u
#define BASE UINT64_C(0x400000)
#ifndef SHF_GNU_RETAIN
#define SHF_GNU_RETAIN (1u << 21)
#endif
typedef struct { uint64_t address, offset; unsigned present; } Place;
static int got_reference(uint16_t machine,uint32_t type) {
    return machine==EM_X86_64 && (type==R_X86_64_GOTPCREL || type==R_X86_64_GOTPCRELX ||
                                 type==R_X86_64_REX_GOTPCRELX || type==R_X86_64_GOTPCREL64);
}
/* Relax a RIP-relative 64-bit GOT load to LEA only for a defined
 * non-preemptible static symbol and the canonical addend. */
static int relax_load(const OcObject *o,const OcReloc *r) {
    if(o->machine!=EM_X86_64 || r->type!=R_X86_64_REX_GOTPCRELX ||
       r->addend!=-4 || r->symbol>=o->ny || r->offset<3 ||
       o->sym[r->symbol].section>=o->ns) return 0;
    const OcSection *src=o->sec+r->section;
    if(!(src->flags&SHF_EXECINSTR) || !src->b.p) return 0;
    const unsigned char *p=src->b.p+r->offset;
    return (p[-3]&0xf8)==0x48 && p[-2]==0x8b && (p[-1]&0xc7)==5;
}
static unsigned class_of(const OcSection *s) {
    if(s->flags&SHF_EXECINSTR) return 0;
    if(s->flags&SHF_WRITE) return 2;
    return 1;
}
/* Mark live sections using an adjacency list indexed by relocation source.
 * Non-allocatable debug data is not a root; retained sections are roots. */
static int mark_sections(const OcObject *o,const char *entry,const ObjChainStaticOptions *opt,
                         unsigned char *live,OcError *e) {
    if(!opt || !opt->gc_sections) {
        for(size_t i=0;i<o->ns;++i) live[i]=(o->sec[i].flags&SHF_ALLOC)!=0;
        return 0;
    }
    if(opt->root_count && !opt->roots) return oc_error(e,"missing GC roots");
    size_t *head=calloc(o->ns+1,sizeof *head), *next=calloc(o->nr+1,sizeof *next),
           *queue=calloc(o->ns+1,sizeof *queue);
    if(!head || !next || !queue) {
        free(head); free(next); free(queue); return oc_error(e,"out of memory");
    }
    size_t end=0;
    for(size_t i=0;i<o->nr;++i) {
        size_t section=o->rel[i].section;
        next[i]=head[section]; head[section]=i+1;
    }
    for(size_t i=0;i<o->ns;++i)
        if((o->sec[i].flags&(SHF_ALLOC|SHF_GNU_RETAIN))==(SHF_ALLOC|SHF_GNU_RETAIN)) {
            live[i]=1; queue[end++]=i;
        }
    for(size_t i=0;i<o->ny;++i) {
        const OcSymbol *sym=o->sym+i;
        if(sym->section>=o->ns || ELF64_ST_BIND(sym->info)==STB_LOCAL ||
           !(o->sec[sym->section].flags&SHF_ALLOC)) continue;
        int root=!strcmp(sym->name,entry);
        for(size_t j=0;!root && j<opt->root_count;++j)
            root=opt->roots[j] && !strcmp(sym->name,opt->roots[j]);
        if(root && !live[sym->section]) { live[sym->section]=1; queue[end++]=sym->section; }
    }
    for(size_t i=0;i<end;++i)
        for(size_t r=head[queue[i]];r;r=next[r-1]) {
            const OcReloc *rel=o->rel+r-1;
            if(!rel->type || rel->symbol==OC_UNDEF) continue;
            uint32_t section=o->sym[rel->symbol].section;
            if(section<o->ns && !live[section] && (o->sec[section].flags&SHF_ALLOC)) {
                live[section]=1; queue[end++]=section;
            }
        }
    free(head); free(next); free(queue); return 0;
}
int oc_static_object_ex(const char *path,const char *entry,const OcObject *object,
                        const ObjChainStaticOptions *opt,OcError *e) {
    const OcObject o=*object; OcBytes out={0}; Place *map=NULL; uint64_t *common=NULL; unsigned char *live=NULL; size_t *got=NULL; size_t got_start=0,got_count=0; int rc=-1;
    Elf64_Ehdr h={0}; Elf64_Phdr ph[4]={{0}};
    if(oc_check(&o,e)) goto end;
    map=calloc(o.ns+1,sizeof *map);
    common=calloc(o.ny+1,sizeof *common);
    live=calloc(o.ns+1,1);
    got=calloc(o.ny+1,sizeof *got);
    if(!map || !common || !live || !got) { oc_error(e,"out of memory"); goto end; }
    if(mark_sections(&o,entry,opt,live,e)) goto end;
    for(size_t j=0;j<o.nr;++j) {
        const OcReloc *r=o.rel+j;
        if(live[r->section] && !relax_load(&o,r) && got_reference(o.machine,r->type)) {
            size_t id=r->symbol==OC_UNDEF?o.ny:r->symbol;
            if(!got[id]) got[id]=++got_count;
        }
    }
    uint64_t base=opt && opt->image_base?opt->image_base:BASE, alignments[3]={PAGE,PAGE,PAGE};
    if(base%PAGE || base>UINT64_MAX-OC_MAX) { oc_error(e,"invalid image base"); goto end; }
    for(size_t j=0;j<o.ns;++j) {
        const OcSection *s=o.sec+j;
        if(!strcmp(s->name,".note.GNU-stack") && (s->flags&SHF_EXECINSTR)) {
            oc_error(e,"executable stack requested"); goto end;
        }
        if(!live[j]) continue;
        if((s->flags&~(uint64_t)(SHF_ALLOC|SHF_WRITE|SHF_EXECINSTR|SHF_MERGE|SHF_STRINGS|SHF_GNU_RETAIN)) ||
           ((s->flags&SHF_WRITE) && (s->flags&SHF_EXECINSTR)) ||
           (s->type!=SHT_PROGBITS && s->type!=SHT_NOBITS &&
            s->type!=SHT_NOTE && s->type!=SHT_X86_64_UNWIND) ||
           (s->type==SHT_NOBITS && class_of(s)!=2)) {
            oc_error(e,"unsupported live section for native static link: %s",s->name); goto end;
        }
        unsigned group=class_of(s);
        if(s->align>alignments[group]) alignments[group]=s->align;
        if(!(opt && opt->image_base) && s->align>base) base=s->align;
    }
    for(size_t j=0;j<o.ny;++j) if(o.sym[j].section==OC_COMMON) {
        if(o.sym[j].value>alignments[2]) alignments[2]=o.sym[j].value;
        if(!(opt && opt->image_base) && o.sym[j].value>base) base=o.sym[j].value;
    }
    for(unsigned group=0;group<3;++group) if(base%alignments[group]) {
        oc_error(e,"image base is incompatible with section alignment"); goto end;
    }
    if(oc_add(&out,NULL,sizeof h+sizeof ph,e)) goto end;
    size_t np=0;
    for(unsigned group=0;group<3;++group) {
        if(oc_pad(&out,PAGE,e)) goto end;
        size_t start=group==0?0:out.n;
        int found=0;
        for(size_t j=0;j<o.ns;++j) {
            OcSection *s=o.sec+j;
            if(!live[j] || class_of(s)!=group || s->type==SHT_NOBITS)
                continue;
            if(oc_pad(&out,s->align,e)) goto end;
            map[j]=(Place){base+out.n,out.n,1};
            if(oc_add(&out,s->b.p,s->b.n,e)) goto end;
            if(s->size) found=1;
        }
        if(group==1 && got_count) {
            if(oc_pad(&out,8,e)) goto end;
            got_start=out.n;
            if(got_count>OC_MAX/8 || oc_add(&out,NULL,got_count*8,e)) goto end;
            found=1;
        }
        uint64_t endmem=out.n;
        for(size_t j=0;j<o.ns;++j) {
            OcSection *s=o.sec+j;
            if(!live[j] || class_of(s)!=group || s->type!=SHT_NOBITS)
                continue;
            endmem=(endmem+s->align-1)&~(s->align-1);
            if(endmem>OC_MAX || s->size>OC_MAX-endmem) {
                oc_error(e,"static image exceeds memory limit"); goto end;
            }
            map[j]=(Place){base+endmem,endmem,1}; endmem+=s->size;
            if(s->size) found=1;
        }
        if(group==2) for(size_t j=0;j<o.ny;++j) if(o.sym[j].section==OC_COMMON) {
            const OcSymbol *sym=o.sym+j;
            endmem=(endmem+sym->value-1)&~(sym->value-1);
            if(endmem>OC_MAX || sym->size>OC_MAX-endmem) {
                oc_error(e,"common symbol storage exceeds memory limit"); goto end;
            }
            common[j]=base+endmem; endmem+=sym->size; found=1;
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
        if(!map[r->section].present || !r->type ||
           (o.machine==EM_RISCV && r->type==R_RISCV_RELAX)) continue;
        uint64_t val=0;
        if (r->symbol != OC_UNDEF) {
            const OcSymbol *s = o.sym + r->symbol;
            if (s->section == OC_ABS) val = s->value;
            else if(s->section==OC_COMMON) val=common[r->symbol];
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
        uint32_t type=r->type;
        int64_t addend=r->addend;
        if(relax_load(&o,r)) {
            out.p[map[r->section].offset+r->offset-2]=0x8d;
            type=R_X86_64_PC32;
        } else if(got_reference(o.machine,type)) {
            size_t id=r->symbol==OC_UNDEF?o.ny:r->symbol;
            size_t off=got_start+(got[id]-1)*8;
            for(unsigned k=0;k<8;++k) out.p[off+k]=(unsigned char)(val>>(k*8));
            val=base+off;
            type=type==R_X86_64_GOTPCREL64?R_X86_64_PC64:R_X86_64_PC32;
        }
        if(o.machine==EM_RISCV && (type==R_RISCV_PCREL_LO12_I || type==R_RISCV_PCREL_LO12_S)) {
            const OcReloc *hi=NULL;
            uint64_t anchor=val+(uint64_t)addend;
            if(r->symbol==OC_UNDEF || addend || o.sym[r->symbol].section>=o.ns) {
                oc_error(e,"invalid RISC-V PCREL_LO12 anchor"); goto end;
            }
            for(size_t k=0;k<o.nr;++k) {
                const OcReloc *candidate=o.rel+k;
                if(candidate->type==R_RISCV_PCREL_HI20 && map[candidate->section].present &&
                   map[candidate->section].address+candidate->offset==anchor) {
                    if(hi) { oc_error(e,"ambiguous RISC-V PCREL_HI20 pair"); goto end; }
                    hi=candidate;
                }
            }
            if(!hi) { oc_error(e,"missing RISC-V PCREL_HI20 pair"); goto end; }
            uint64_t target=0;
            if(hi->symbol!=OC_UNDEF) {
                const OcSymbol *sym=o.sym+hi->symbol;
                if(sym->section==OC_ABS) target=sym->value;
                else if(sym->section==OC_COMMON) target=common[hi->symbol];
                else if(sym->section<o.ns && map[sym->section].present)
                    target=map[sym->section].address+sym->value;
                else if(sym->section!=OC_UNDEF || ELF64_ST_BIND(sym->info)!=STB_WEAK) {
                    oc_error(e,"unresolved RISC-V PCREL_HI20 target"); goto end;
                }
            }
            val=target+(uint64_t)hi->addend-anchor; addend=0;
            type=type==R_RISCV_PCREL_LO12_I?R_RISCV_LO12_I:R_RISCV_LO12_S;
        }
        if(oc_fix_target(o.machine,out.p+map[r->section].offset+r->offset,available,type,val,
                  addend,map[r->section].address+r->offset,e)) goto end;
    }
    memcpy(h.e_ident,ELFMAG,SELFMAG); h.e_ident[EI_CLASS]=ELFCLASS64;
    h.e_ident[EI_DATA]=ELFDATA2LSB; h.e_ident[EI_VERSION]=EV_CURRENT;
    h.e_type=ET_EXEC; h.e_machine=o.machine; h.e_version=EV_CURRENT;
    h.e_flags=o.elf_flags;
    h.e_ehsize=sizeof h; h.e_phoff=sizeof h; h.e_phentsize=sizeof *ph; h.e_phnum=(uint16_t)np;
    memcpy(out.p,&h,sizeof h); memcpy(out.p+sizeof h,ph,np*sizeof *ph);
    rc=oc_write_mode(path,out.p,out.n,0700,e);
end: free(got); free(live); free(common); free(map); free(out.p); return rc;
}
int oc_static_object(const char *path,const char *entry,const OcObject *object,OcError *e) {
    return oc_static_object_ex(path,entry,object,NULL,e);
}
int oc_static(const char *path,const char *entry,const char *const *inputs,size_t n,OcError *e) {
    OcObject o={0};
    int rc=oc_combine(&o,inputs,n,entry,e);
    if(!rc) rc=oc_static_object(path,entry,&o,e);
    oc_free(&o); return rc;
}
