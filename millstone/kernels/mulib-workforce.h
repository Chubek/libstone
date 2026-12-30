/* Evaluate shift coverage against per-slot minimum staffing.
 * Define MULIB_IMPL_WORKFORCE in exactly one C translation unit.
 * See manual/mulib-workforce.md for scope and ownership.
 */
#ifndef MULIB_WORKFORCE_H
#define MULIB_WORKFORCE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {size_t first,last;uint32_t staff;} mulib_workforce_shift;
int mulib_workforce_coverage(const mulib_workforce_shift *s,size_t n,const uint32_t *demand,size_t slots,uint64_t *coverage,uint64_t *shortage);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WORKFORCE) && !defined(MULIB_WORKFORCE_IMPLEMENTED)
#define MULIB_WORKFORCE_IMPLEMENTED
int mulib_workforce_coverage(const mulib_workforce_shift *s,size_t n,const uint32_t *demand,size_t slots,uint64_t *coverage,uint64_t *shortage){
    if(!s||!demand||!coverage||!shortage)return 0;
    for(size_t i=0;i<n;i++)if(s[i].first>=s[i].last||s[i].last>slots)return 0;
    for(size_t j=0;j<slots;j++){
        uint64_t v=0;
        for(size_t i=0;i<n;i++)if(s[i].first<=j&&j<s[i].last){
            if(s[i].staff>UINT64_MAX-v)return 0;
            v+=s[i].staff;
        }
        coverage[j]=v;
        shortage[j]=v<demand[j]?demand[j]-v:0;
    }
    return 1;
}
#endif
