/** @file mulib-elfdyntab.h
 * @brief Read bounded ELF32/ELF64 PT_DYNAMIC entries and strings.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFDYNTAB_H
#define MULIB_ELFDYNTAB_H
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { const unsigned char *data; size_t count; unsigned width; int be; } mulib_elfdyntab;
typedef struct { uint64_t tag,value; } mulib_elfdyntab_entry;
/* Tags are raw unsigned bit patterns; count excludes DT_NULL.
 * Trailing complete records after first DT_NULL are ignored. */
static inline int mulib_elfdyntab_open(mulib_elfdyntab *out,const unsigned char *p,
    size_t n,unsigned bits,int be)
{
    size_t step;
    if(!out||!p||(bits!=32&&bits!=64)||(be!=0&&be!=1)) return 0;
    step=bits/4;
    if(n%step) return 0;
    for(size_t i=0;i<n/step;++i) {
        mulib_bincursor c={p,n,i*step};
        uint64_t tag;
        if(!mulib_bincursor_read(&c,bits/8,be,&tag)) return 0;
        if(!tag) {
            mulib_elfdyntab d={p,i,bits/8,be};
            *out=d; return 1;
        }
    }
    return 0;
}
static inline int mulib_elfdyntab_get(const mulib_elfdyntab *d,size_t i,mulib_elfdyntab_entry *out)
{
    mulib_elfdyntab_entry e;
    if(!d||!d->data||!out||i>=d->count||(d->width!=4&&d->width!=8)||
       d->count>SIZE_MAX/(2*d->width)) return 0;
    mulib_bincursor c={d->data,d->count*2*d->width,i*2*d->width};
    if(!mulib_bincursor_read(&c,d->width,d->be,&e.tag)||
       !mulib_bincursor_read(&c,d->width,d->be,&e.value)) return 0;
    *out=e; return 1;
}
/* nth==0 first occurrence; useful for repeated DT_NEEDED tags. */
static inline int mulib_elfdyntab_find(const mulib_elfdyntab *d,uint64_t tag,size_t nth,uint64_t *value)
{
    mulib_elfdyntab_entry e;
    if(!d||!value||!tag) return 0;
    for(size_t i=0;i<d->count;++i) {
        if(!mulib_elfdyntab_get(d,i,&e)) return 0;
        if(e.tag==tag && nth--==0) { *value=e.value; return 1; }
    }
    return 0;
}
static inline int mulib_elfdyntab_string(const unsigned char *p,size_t n,uint64_t off,
    const char **name,size_t *length)
{
    const unsigned char *end;
    if(!p||!name||!length||off>=n) return 0;
    end=(const unsigned char *)memchr(p+(size_t)off,0,n-(size_t)off);
    if(!end) return 0;
    *name=(const char *)(p+(size_t)off); *length=(size_t)(end-(p+(size_t)off)); return 1;
}

#ifdef __cplusplus
}
#endif
#endif
