/* Query deterministic fault intervals and masks.
 * Define MULIB_IMPL_FAULTINJECT in exactly one C translation unit.
 * See manual/mulib-faultinject.md for scope and ownership.
 */
#ifndef MULIB_FAULTINJECT_H
#define MULIB_FAULTINJECT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t start,end,mask;} mulib_faultinject_fault;
int mulib_faultinject_active(const mulib_faultinject_fault *f,size_t n,uint64_t now,uint64_t *mask);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_FAULTINJECT) && !defined(MULIB_FAULTINJECT_IMPLEMENTED)
#define MULIB_FAULTINJECT_IMPLEMENTED
int mulib_faultinject_active(const mulib_faultinject_fault *f,size_t n,uint64_t now,uint64_t *mask){
    if(!f||!mask)return 0;
    uint64_t v=0;
    for(size_t i=0;i<n;i++){
        if(f[i].end<f[i].start)return 0;
        if(now>=f[i].start&&now<f[i].end)v|=f[i].mask;
    }
    *mask=v;
    return 1;
}
#endif
