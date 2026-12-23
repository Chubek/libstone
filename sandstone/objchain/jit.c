#define _GNU_SOURCE
#include "sdk_internal.h"
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct { char *name; void *address; } Export;
struct ObjChainImage { void *base; size_t length; Export *exports; size_t count; };
void objchain_jit_destroy(ObjChainImage *img) {
    if(!img) return;
    if(img->base) munmap(img->base,img->length);
    for(size_t i=0;i<img->count;++i) free(img->exports[i].name);
    free(img->exports); free(img);
}
void *objchain_jit_lookup(const ObjChainImage *img,const char *name) {
    if(img && name) for(size_t i=0;i<img->count;++i)
        if(!strcmp(img->exports[i].name,name)) return img->exports[i].address;
    return NULL;
}
ObjChainImage *objchain_jit_load(const ObjChainObject *obj,ObjChainError *error) {
    OcError e={0};
#if !defined(__x86_64__)
    (void)obj; oc_sdk_result(oc_error(&e,"JIT requires an AMD64 host"),&e,error); return NULL;
#else
    ObjChainImage *img=NULL;
    size_t *offset=NULL,*span=NULL;
    uint64_t *symbols=NULL;
    unsigned char *defined=NULL;
    if(!obj || obj->object.machine!=EM_X86_64) { oc_error(&e,"JIT requires AMD64 object"); goto fail; }
    const OcObject *o=&obj->object;
    if(oc_check(o,&e)) goto fail;
    long page_=sysconf(_SC_PAGESIZE);
    if(page_<=0 || !oc_alignment((uint64_t)page_)) { oc_error(&e,"invalid host page size"); goto fail; }
    size_t page=(size_t)page_, total=0;
    img=calloc(1,sizeof *img);
    offset=calloc(o->ns+1,sizeof *offset); span=calloc(o->ns+1,sizeof *span);
    symbols=calloc(o->ny+1,sizeof *symbols); defined=calloc(o->ny+1,1);
    if(!img || !offset || !span || !symbols || !defined ||
       !(img->exports=calloc(o->ny+1,sizeof *img->exports))) {
        oc_error(&e,"out of memory"); goto fail;
    }
    for(size_t i=0;i<o->ns;++i) {
        const OcSection *s=o->sec+i;
        if(!strcmp(s->name,".note.GNU-stack") && (s->flags&SHF_EXECINSTR)) {
            oc_error(&e,"JIT rejects executable stack"); goto fail;
        }
        if(!(s->flags&SHF_ALLOC)) continue;
        if(s->align>page || (s->flags&SHF_TLS) ||
           (s->flags&(SHF_WRITE|SHF_EXECINSTR))==(SHF_WRITE|SHF_EXECINSTR) ||
           (s->type!=SHT_PROGBITS && s->type!=SHT_NOBITS && s->type!=SHT_X86_64_UNWIND)) {
            oc_error(&e,"unsupported JIT section: %s",s->name); goto fail;
        }
        span[i]=(size_t)((s->size?page-1+s->size:page)&~(page-1));
        if(span[i]>OC_MAX-total) { oc_error(&e,"JIT image exceeds budget"); goto fail; }
        offset[i]=total; total+=span[i];
    }
    for(size_t i=0;i<o->ny;++i) if(o->sym[i].section==OC_COMMON) {
        const OcSymbol *s=o->sym+i;
        if(s->value>page || s->size>OC_MAX-total) { oc_error(&e,"unsupported JIT common symbol"); goto fail; }
        size_t start=(total+page-1)&~(page-1);
        size_t length=(size_t)((s->size?page-1+s->size:page)&~(page-1));
        if(start>OC_MAX || length>OC_MAX-start) { oc_error(&e,"JIT image exceeds budget"); goto fail; }
        symbols[i]=start; total=start+length;
    }
    if(!total) { oc_error(&e,"empty JIT image"); goto fail; }
    img->length=total;
    img->base=mmap(NULL,total,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(img->base==MAP_FAILED) { img->base=NULL; oc_error(&e,"JIT mmap failed"); goto fail; }
    unsigned char *base=img->base;
    for(size_t i=0;i<o->ns;++i)
        if(span[i] && o->sec[i].b.n) memcpy(base+offset[i],o->sec[i].b.p,o->sec[i].b.n);
    for(size_t i=0;i<o->ny;++i) {
        const OcSymbol *s=o->sym+i;
        if(s->section==OC_ABS) { defined[i]=1; symbols[i]=s->value; }
        else if(s->section==OC_COMMON) { defined[i]=1; symbols[i]+=(uintptr_t)base; }
        else if(s->section<o->ns && span[s->section]) {
            defined[i]=1; symbols[i]=(uintptr_t)(base+offset[s->section])+s->value;
        }
        if(defined[i] && *s->name && ELF64_ST_BIND(s->info)!=STB_LOCAL) {
            if(objchain_jit_lookup(img,s->name)) { oc_error(&e,"duplicate JIT export: %s",s->name); goto fail; }
            Export *x=img->exports+img->count;
            x->name=oc_string(s->name,&e); if(!x->name) goto fail;
            x->address=(void *)(uintptr_t)symbols[i]; ++img->count;
        }
    }
    for(size_t i=0;i<o->nr;++i) {
        const OcReloc *r=o->rel+i;
        if(!span[r->section] || !r->type) continue;
        uint64_t val=0;
        if(r->symbol!=OC_UNDEF) {
            const OcSymbol *s=o->sym+r->symbol;
            if(defined[r->symbol]) val=symbols[r->symbol];
            else if(s->section!=OC_UNDEF || ELF64_ST_BIND(s->info)!=STB_WEAK) {
                oc_error(&e,"unresolved JIT symbol: %s",s->name); goto fail;
            }
        }
        unsigned char *dst=base+offset[r->section]+r->offset;
        if(oc_fix(dst,(size_t)(o->sec[r->section].size-r->offset),r->type,val,r->addend,(uintptr_t)dst,&e))
            goto fail;
    }
    /* Every section has exclusive pages. No executable page remains writable. */
    for(size_t i=0;i<o->ns;++i) if(span[i]) {
        const OcSection *s=o->sec+i;
        int prot=PROT_READ|(s->flags&SHF_EXECINSTR?PROT_EXEC:s->flags&SHF_WRITE?PROT_WRITE:0);
        if(mprotect(base+offset[i],span[i],prot)) { oc_error(&e,"JIT mprotect failed"); goto fail; }
    }
    free(offset); free(span); free(symbols); free(defined);
    oc_sdk_result(0,&e,error); return img;
fail:
    free(offset); free(span); free(symbols); free(defined); objchain_jit_destroy(img);
    oc_sdk_result(-1,&e,error); return NULL;
#endif
}
