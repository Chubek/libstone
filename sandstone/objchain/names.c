#include "objchain.h"
#include <stdlib.h>
#include <string.h>
static size_t slot(const OcIndex *m,const char *s) {
    uint64_t h=UINT64_C(14695981039346656037);
    for(const unsigned char *p=(const unsigned char *)s;*p;++p)
        h=(h^*p)*UINT64_C(1099511628211);
    size_t i=(size_t)h&(m->cap-1);
    while(m->p[i].name && strcmp(m->p[i].name,s)) i=(i+1)&(m->cap-1);
    return i;
}
int oc_find(const OcIndex *m,const char *s,uint32_t *id) {
    if(!m->cap) return 0;
    OcEntry b=m->p[slot(m,s)]; if(!b.name) return 0;
    *id=b.value; return 1;
}
int oc_index(OcIndex *m,const char *s,uint32_t id,OcError *e) {
    if(m->n>=m->cap/2) {
        size_t c=m->cap?2*m->cap:32;
        if(c>OC_MAX/sizeof(OcEntry)) return oc_error(e,"name index limit");
        OcIndex next={calloc(c,sizeof(OcEntry)),m->n,c};
        if(!next.p) return oc_error(e,"out of memory");
        for(size_t i=0;i<m->cap;++i)
            if(m->p[i].name) next.p[slot(&next,m->p[i].name)]=m->p[i];
        free(m->p); *m=next;
    }
    size_t i=slot(m,s);
    if(!m->p[i].name) ++m->n;
    m->p[i]=(OcEntry){s,id}; return 0;
}
