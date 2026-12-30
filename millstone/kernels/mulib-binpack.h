/* First-fit one-dimensional bin packing.
 * Define MULIB_IMPL_BINPACK in exactly one C translation unit.
 * See manual/mulib-binpack.md for scope and ownership.
 */
#ifndef MULIB_BINPACK_H
#define MULIB_BINPACK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_binpack_firstfit(const uint32_t *items,size_t n,uint32_t capacity,uint32_t *remaining,size_t cap,size_t *bins,size_t *assignment);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_BINPACK) && !defined(MULIB_BINPACK_IMPLEMENTED)
#define MULIB_BINPACK_IMPLEMENTED
int mulib_binpack_firstfit(const uint32_t *items,size_t n,uint32_t capacity,uint32_t *remaining,size_t cap,size_t *bins,size_t *assignment){
    if(!items||!remaining||!bins||!assignment||!capacity)return 0;
    for(size_t i=0;i<n;i++)if(!items[i]||items[i]>capacity)return 0;
    size_t used=0;
    for(size_t i=0;i<n;i++){
        size_t j=0;
        while(j<used&&remaining[j]<items[i])j++;
        if(j==used){
            if(used==cap)return 0;
            remaining[used++]=capacity;
        }
        remaining[j]-=items[i];
        assignment[i]=j;
    }
    *bins=used;
    return 1;
}
#endif
