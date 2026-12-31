/* Allocate from ordered lots without partially modifying quantities on insufficient stock.
 * Define MULIB_IMPL_LOTALLOC in exactly one C translation unit.
 * See manual/mulib-lotalloc.md for scope and ownership.
 */
#ifndef MULIB_LOTALLOC_H
#define MULIB_LOTALLOC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t lot,available;} mulib_lotalloc_lot;
int mulib_lotalloc_plan(const mulib_lotalloc_lot *lots,size_t n,uint64_t want,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_LOTALLOC) && !defined(MULIB_LOTALLOC_IMPLEMENTED)
#define MULIB_LOTALLOC_IMPLEMENTED
int mulib_lotalloc_plan(const mulib_lotalloc_lot *lots,size_t n,uint64_t want,uint64_t *out) {
    if(!lots||!out||!want)return 0;
    uint64_t left=want;
    for(size_t i=0;i<n;i++){
        if(!lots[i].lot)return 0;
        for(size_t j=0;j<i;j++)if(lots[j].lot==lots[i].lot)return 0;
        left-=lots[i].available<left?lots[i].available:left;
    }
    if(left)return 0;
    left=want;
    for(size_t i=0;i<n;i++){
        out[i]=lots[i].available<left?lots[i].available:left;
        left-=out[i];
    }
    return 1;
}
#endif
