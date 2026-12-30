/* Find a contiguous suffix in ordered sequence references.
 * Define MULIB_IMPL_REPLICALOG in exactly one C translation unit.
 * See manual/mulib-replicalog.md for scope and ownership.
 */
#ifndef MULIB_REPLICALOG_H
#define MULIB_REPLICALOG_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_replicalog_suffix(const uint64_t *seq,size_t n,uint64_t checkpoint,size_t *first);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_REPLICALOG) && !defined(MULIB_REPLICALOG_IMPLEMENTED)
#define MULIB_REPLICALOG_IMPLEMENTED
int mulib_replicalog_suffix(const uint64_t *seq,size_t n,uint64_t checkpoint,size_t *first){
    if(!seq||!first)return 0;
    for(size_t i=1;i<n;i++)if(seq[i-1]==UINT64_MAX||seq[i]!=seq[i-1]+1)return 0;
    size_t i=0;
    while(i<n&&seq[i]<=checkpoint)i++;
    if(i<n&&(checkpoint==UINT64_MAX||seq[i]!=checkpoint+1))return 0;
    *first=i;
    return 1;
}
#endif
