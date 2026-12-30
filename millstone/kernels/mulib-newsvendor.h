/* Empirical critical-fractile order quantity from sorted demand samples.
 * Define MULIB_IMPL_NEWSVENDOR in exactly one C translation unit.
 * See manual/mulib-newsvendor.md for scope and ownership.
 */
#ifndef MULIB_NEWSVENDOR_H
#define MULIB_NEWSVENDOR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_newsvendor_choose(const uint32_t *sorted,size_t n,double under,double over,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NEWSVENDOR) && !defined(MULIB_NEWSVENDOR_IMPLEMENTED)
#define MULIB_NEWSVENDOR_IMPLEMENTED
int mulib_newsvendor_choose(const uint32_t *sorted,size_t n,double under,double over,uint32_t *out){
    if(!sorted||!n||!out||!isfinite(under)||!isfinite(over)||under<0||over<0||!isfinite(under+over)||under+over<=0)return 0;
    for(size_t i=1;i<n;i++)if(sorted[i]<sorted[i-1])return 0;
    double q=under/(under+over);
    for(size_t i=0;i<n;i++)if((double)(i+1)/(double)n>=q){
        *out=sorted[i];
        return 1;
    }
    *out=sorted[n-1];
    return 1;
}
#endif
