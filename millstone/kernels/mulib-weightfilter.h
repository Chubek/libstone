/* Detect stability within a caller-supplied sample window and tolerance.
 * Define MULIB_IMPL_WEIGHTFILTER in exactly one C translation unit.
 * See manual/mulib-weightfilter.md for scope and ownership.
 */
#ifndef MULIB_WEIGHTFILTER_H
#define MULIB_WEIGHTFILTER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_weightfilter_stable(const int32_t *samples,size_t n,uint32_t tolerance,int32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WEIGHTFILTER) && !defined(MULIB_WEIGHTFILTER_IMPLEMENTED)
#define MULIB_WEIGHTFILTER_IMPLEMENTED
int mulib_weightfilter_stable(const int32_t *samples,size_t n,uint32_t tolerance,int32_t *out){
    if(!samples||!n||!out)return 0;
    int32_t lo=samples[0],hi=lo;
    for(size_t i=1;i<n;i++){
        if(samples[i]<lo)lo=samples[i];
        if(samples[i]>hi)hi=samples[i];
    }
    if((uint64_t)((int64_t)hi-lo)>tolerance)return 0;
    *out=samples[n-1];
    return 1;
}
#endif
