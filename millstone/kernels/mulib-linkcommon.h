/** @file mulib-linkcommon.h
 * @brief Coalesce and allocate ELF common symbol declarations.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_LINKCOMMON_H
#define MULIB_LINKCOMMON_H
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { const char *name; uint64_t size, align; int overridden; } mulib_linkcommon_decl;
typedef struct { size_t representative; uint64_t address, size, align; int overridden; } mulib_linkcommon_slot;
/* Same-name declarations coalesce at max size/alignment. overridden marks an
 * externally resolved strong definition; no allocation for that name.
 * First declaration gives deterministic placement order. Output n slots;
 * may be partially written on range failure. */
static inline int mulib_linkcommon_plan(const mulib_linkcommon_decl *d,size_t n,
    uint64_t base,uint64_t limit,mulib_linkcommon_slot *out,uint64_t *end)
{
    uint64_t at=base;
    if((n&&(!d||!out))||!end||base>limit) return 0;
    for(size_t i=0;i<n;++i)
        if(!d[i].name||!d[i].name[0]||!d[i].align||(d[i].align&(d[i].align-1))||
           (d[i].overridden!=0&&d[i].overridden!=1)) return 0;
    for(size_t i=0;i<n;++i) {
        size_t j=0;
        for(;j<i;++j) if(!strcmp(d[i].name,d[j].name)) break;
        if(j<i) { out[i]=out[j]; continue; }
        mulib_linkcommon_slot s={i,0,d[i].size,d[i].align,d[i].overridden};
        for(j=i+1;j<n;++j) if(!strcmp(d[i].name,d[j].name)) {
            if(d[j].size>s.size) s.size=d[j].size;
            if(d[j].align>s.align) s.align=d[j].align;
            s.overridden|=d[j].overridden;
        }
        if(!s.overridden) {
            if(!mulib_binalign_up(at,s.align,&s.address)||s.address>limit||
               s.size>limit-s.address) return 0;
            at=s.address+s.size;
        }
        out[i]=s;
    }
    *end=at; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
