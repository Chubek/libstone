#include "objchain.h"
#include <stdlib.h>
#include <string.h>
void oc_free(OcObject *o) {
    for(size_t i=0;i<o->ns;++i) { free(o->sec[i].name); free(o->sec[i].b.p); }
    for(size_t i=0;i<o->ny;++i) free(o->sym[i].name);
    free(o->sec); free(o->sym); free(o->rel); *o=(OcObject){0};
}
int oc_symbol(OcObject *o,OcSymbol s,uint32_t *id,OcError *e) {
    if(!s.name || (s.section>=o->ns && s.section!=OC_ABS && s.section!=OC_UNDEF && s.section!=OC_COMMON))
        return oc_error(e,"invalid symbol");
    size_t name_size=strlen(s.name)+1;
    if(name_size>OC_MAX-o->name_total) return oc_error(e,"object name budget exceeded");
    void *v=oc_reserve(o->sym,&o->cy,o->ny+1,sizeof *o->sym,e);
    if(!v) return -1;
    o->sym=v; s.name=oc_string(s.name,e); if(!s.name) return -1;
    o->name_total+=name_size;
    *id=(uint32_t)o->ny; o->sym[o->ny++]=s; return 0;
}
int oc_reloc(OcObject *o,OcReloc r,OcError *e) {
    if(r.section>=o->ns || (r.symbol>=o->ny && r.symbol!=OC_UNDEF))
        return oc_error(e,"invalid relocation index");
    void *v=oc_reserve(o->rel,&o->cr,o->nr+1,sizeof *o->rel,e);
    if(!v) return -1;
    o->rel=v; o->rel[o->nr++]=r; return 0;
}
int oc_check(const OcObject *o,OcError *e) {
    if(!oc_target_name(o->machine)) return oc_error(e,"unsupported ELF machine %u",o->machine);
    for(size_t i=0;i<o->ns;++i) {
        const OcSection *s=o->sec+i;
        if(!s->name || !*s->name || !oc_alignment(s->align) || s->size>OC_MAX ||
           s->b.n!=(s->type==SHT_NOBITS?0:s->size))
            return oc_error(e,"invalid section %zu",i);
    }
    for(size_t i=0;i<o->ny;++i) {
        const OcSymbol *s=o->sym+i;
        if(!s->name || s->vis>3 || (s->section>=o->ns && s->section!=OC_ABS && s->section!=OC_UNDEF && s->section!=OC_COMMON) ||
           (s->section==OC_COMMON && (!oc_alignment(s->value) || s->size>OC_MAX ||
               ELF64_ST_BIND(s->info)!=STB_GLOBAL)) ||
           (s->section<o->ns && !oc_range(o->sec[s->section].size,s->value,s->size)))
            return oc_error(e,"invalid symbol %zu",i);
    }
    for(size_t i=0;i<o->nr;++i) {
        const OcReloc *r=o->rel+i; int w=oc_target_width(o->machine,r->type);
        if(r->section>=o->ns || (r->symbol>=o->ny && r->symbol!=OC_UNDEF) ||
           !oc_range(o->sec[r->section].size,r->offset,w<0?0u:(unsigned)w) ||
           (w && o->sec[r->section].type==SHT_NOBITS))
            return oc_error(e,"invalid relocation %zu",i);
    }
    return 0;
}
