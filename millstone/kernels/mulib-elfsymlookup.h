/** @file mulib-elfsymlookup.h
 * @brief Resolve eligible ELF symbol definitions within caller-ordered scope.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFSYMLOOKUP_H
#define MULIB_ELFSYMLOOKUP_H
#include "mulib-symversion.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name,*version;
    size_t module;
    uint64_t value;
    unsigned binding,visibility,type;
    int defined,default_version;
} mulib_elfsymlookup_candidate;
/* Scope lists modules in interposition order. Candidate table is in
 * per-module symbol order. Only GLOBAL/WEAK definitions participate.
 * Hidden/internal definitions excluded (resolve local references separately).
 * Protected symbols from requesting module take precedence. requested_type
 * zero allows any except TLS; 6 selects TLS. Type FUNC also accepts IFUNC.
 * prefer_strong implements optional weak fallback. No address arithmetic.
 * Results 1 found, 0 absent, -1 bad arguments; output unchanged if not found. */
static inline int mulib_elfsymlookup_eligible(const mulib_elfsymlookup_candidate *c,
    const char *name,const char *ver,unsigned type)
{
    return c->name&&c->defined&&(c->binding==1||c->binding==2)&&
        (c->visibility==0||c->visibility==3)&&
        ((type==0&&c->type!=6)||(type==2&&(c->type==2||c->type==10))||type==c->type)&&
        !strcmp(c->name,name)&&mulib_symversion_match(ver,c->version,c->default_version);
}
static inline int mulib_elfsymlookup_find(const mulib_elfsymlookup_candidate *a,size_t n,
    const size_t *scope,size_t ns,size_t requester,const char *name,const char *ver,
    unsigned type,int prefer_strong,size_t *index)
{
    size_t weak=SIZE_MAX;
    if((n&&!a)||(ns&&!scope)||!name||!*name||!index) return -1;
    for(size_t i=0;i<n;++i)
        if(a[i].module==requester&&a[i].visibility==3&&
           mulib_elfsymlookup_eligible(&a[i],name,ver,type)) { *index=i; return 1; }
    for(size_t j=0;j<ns;++j)
        for(size_t i=0;i<n;++i) if(a[i].module==scope[j]&&
           mulib_elfsymlookup_eligible(&a[i],name,ver,type)) {
            if(!prefer_strong||a[i].binding==1) { *index=i; return 1; }
            if(weak==SIZE_MAX) weak=i;
        }
    if(weak!=SIZE_MAX) { *index=weak; return 1; }
    return 0;
}

#ifdef __cplusplus
}
#endif
#endif
