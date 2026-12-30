/** @file mulib-asmlocal.h
 * @brief Resolve nearest forward/backward numeric assembly labels.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ASMLOCAL_H
#define MULIB_ASMLOCAL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint32_t number; size_t section; uint64_t order, value; } mulib_asmlocal_label;
/* order is a strictly ordered source event index, independent of byte offset.
 * Caller chooses section scope. Duplicate nearest source events are invalid. */
static inline int mulib_asmlocal_find(const mulib_asmlocal_label *a,size_t n,
    uint32_t number,size_t section,uint64_t order,int forward,uint64_t *value)
{
    size_t best=SIZE_MAX;
    int duplicate=0;
    if((n&&!a)||!value||(forward!=0&&forward!=1)) return 0;
    for(size_t i=0;i<n;++i) {
        if(a[i].number!=number || a[i].section!=section ||
           (forward?a[i].order<=order:a[i].order>=order)) continue;
        if(best==SIZE_MAX || (forward?a[i].order<a[best].order:a[i].order>a[best].order)) {
            best=i; duplicate=0;
        } else if(a[i].order==a[best].order) duplicate=1;
    }
    if(best==SIZE_MAX||duplicate) return 0;
    *value=a[best].value; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
