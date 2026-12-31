/* Compute Manhattan distance and path length over a grid warehouse route.
 * Define MULIB_IMPL_PICKPATH in exactly one C translation unit.
 * See manual/mulib-pickpath.md for scope and ownership.
 */
#ifndef MULIB_PICKPATH_H
#define MULIB_PICKPATH_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {int32_t x,y;} mulib_pickpath_point;
uint64_t mulib_pickpath_distance(mulib_pickpath_point a,mulib_pickpath_point b);
int mulib_pickpath_length(const mulib_pickpath_point *p,size_t n,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PICKPATH) && !defined(MULIB_PICKPATH_IMPLEMENTED)
#define MULIB_PICKPATH_IMPLEMENTED
uint64_t mulib_pickpath_distance(mulib_pickpath_point a,mulib_pickpath_point b){
    int64_t x=(int64_t)a.x-b.x,y=(int64_t)a.y-b.y;
    return (uint64_t)(x<0?-x:x)+(uint64_t)(y<0?-y:y);
}
int mulib_pickpath_length(const mulib_pickpath_point *p,size_t n,uint64_t *out){
    if(!p||!out)return 0;
    uint64_t v=0;
    for(size_t i=1;i<n;i++){
        uint64_t d=mulib_pickpath_distance(p[i-1],p[i]);
        if(d>UINT64_MAX-v)return 0;
        v+=d;
    }
    *out=v;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_PICKPATH_EXT_H
#define MULIB_PICKPATH_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_pickpath_nearest(const mulib_pickpath_point *p,size_t n,mulib_pickpath_point start,size_t *order,uint8_t *seen,uint64_t *length) {
    if(!p||!order||!seen||!length)return 0;
    memset(seen,0,n);uint64_t sum=0;
    for(size_t i=0;i<n;i++){
        size_t k=n;uint64_t best=0;
        for(size_t j=0;j<n;j++)if(!seen[j]){
            uint64_t d=mulib_pickpath_distance(start,p[j]);
            if(k==n||d<best){k=j;best=d;}
        }
        if(!mulib_im_add(sum,best,&sum))return 0;
        seen[k]=1;order[i]=k;start=p[k];
    }
    *length=sum;return 1;
}
#endif /* MULIB_PICKPATH_EXT_H */
