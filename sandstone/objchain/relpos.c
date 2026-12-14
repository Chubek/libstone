#include "objchain.h"
#include <stdlib.h>

/* Keep input contributions distinct; final section layout is the host
 * linker's job. Only symbol indices, not section offsets, are rewritten. */
static int transfer(OcObject *out,OcIndex *names,const OcObject *in,OcError *e) {
    uint32_t *map=calloc(in->ny+1,sizeof *map);
    if(!map) return oc_error(e,"out of memory");
    int rc=-1;
    uint32_t bias=(uint32_t)out->ns;
    for(size_t j=0;j<in->ns;++j) {
        const OcSection *s=in->sec+j; uint32_t id;
        if(oc_section(out,s->name,s->type,s->flags,s->align,&id,e) ||
           oc_contents(out,id,s->b.p,(size_t)s->size,e)) goto done;
        out->sec[id].entsize=s->entsize;
    }
    for(size_t j=0;j<in->ny;++j) {
        OcSymbol s=in->sym[j];
        if(s.section<in->ns) s.section+=bias;
        unsigned bind=ELF64_ST_BIND(s.info);
        if(bind==STB_LOCAL) {
            if(oc_symbol(out,s,&map[j],e)) goto done;
            continue;
        }
        if((bind!=STB_GLOBAL && bind!=STB_WEAK) || !*s.name) {
            oc_error(e,"unsupported binding on symbol '%s'",s.name); goto done;
        }
        if(!oc_find(names,s.name,&map[j])) {
            if(oc_symbol(out,s,&map[j],e) ||
               oc_index(names,out->sym[map[j]].name,map[j],e)) goto done;
            continue;
        }
        OcSymbol *prev=out->sym+map[j];
        unsigned oldbind=ELF64_ST_BIND(prev->info);
        int defined=s.section!=OC_UNDEF, olddef=prev->section!=OC_UNDEF;
        if(defined && olddef && bind==STB_GLOBAL && oldbind==STB_GLOBAL) {
            oc_error(e,"duplicate strong definition: %s",s.name); goto done;
        }
        if(s.vis && prev->vis && s.vis!=prev->vis) {
            oc_error(e,"conflicting visibility: %s",s.name); goto done;
        }
        unsigned char vis=s.vis?s.vis:prev->vis;
        if((defined && (!olddef || (bind==STB_GLOBAL && oldbind==STB_WEAK))) ||
           (!defined && !olddef && bind==STB_GLOBAL && oldbind==STB_WEAK)) {
            s.name=prev->name; *prev=s;
        }
        prev->vis=vis;
    }
    for(size_t j=0;j<in->nr;++j) {
        OcReloc r=in->rel[j]; r.section+=bias; r.symbol=map[r.symbol];
        if(oc_reloc(out,r,e)) goto done;
    }
    rc=0;
done: free(map); return rc;
}
int oc_combine(OcObject *result,const char *const *inputs,size_t n,OcError *e) {
    OcObject out={0}; OcIndex names={0}; int rc=-1;
    if(!n) return oc_error(e,"partial link needs at least one object");
    for(size_t i=0;i<n;++i) {
        OcObject in={0};
        int fail=oc_elf_read(inputs[i],&in,e);
        if(!fail) fail=transfer(&out,&names,&in,e);
        oc_free(&in);
        if(fail) goto done;
    }
    *result=out; out=(OcObject){0}; rc=0;
done: oc_free(&out); free(names.p); return rc;
}

int oc_partial(const char *output,const char *const *inputs,size_t n,OcError *e) {
    OcObject out={0};
    int rc=oc_combine(&out,inputs,n,e);
    if(!rc) rc=oc_elf_write(output,&out,e);
    oc_free(&out); return rc;
}
