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
