#include "objchain.h"
#include <string.h>
int oc_section(OcObject *o,const char *name,uint32_t type,uint64_t flags,
               uint64_t align,uint32_t *id,OcError *e) {
    if(!name || !*name || !oc_alignment(align)) return oc_error(e,"invalid section name or alignment");
    size_t name_size=strlen(name)+1;
    if(name_size>OC_MAX-o->name_total) return oc_error(e,"object name budget exceeded");
    void *v=oc_reserve(o->sec,&o->cs,o->ns+1,sizeof *o->sec,e);
    if(!v) return -1;
    o->sec=v;
    char *copy=oc_string(name,e); if(!copy) return -1;
    o->name_total+=name_size;
    *id=(uint32_t)o->ns;
    o->sec[o->ns++]=(OcSection){.name=copy,.type=type,.flags=flags,.align=align};
    return 0;
}
int oc_contents(OcObject *o,uint32_t id,const void *p,size_t n,OcError *e) {
    if(id>=o->ns) return oc_error(e,"unknown section");
    OcSection *s=&o->sec[id];
    if(n>OC_MAX-o->contents_total) return oc_error(e,"object content budget exceeded");
    if(s->type==SHT_NOBITS) {
        if(p && n) return oc_error(e,"bytes cannot be stored in NOBITS");
    } else if(oc_add(&s->b,p,n,e)) return -1;
    o->contents_total+=n; s->size+=n; return 0;
}
