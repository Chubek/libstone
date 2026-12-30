/* Aggregate quantities into age buckets with increasing upper boundaries.
 * Define MULIB_IMPL_STOCKAGING in exactly one C translation unit.
 * See manual/mulib-stockaging.md for scope and ownership.
 */
#ifndef MULIB_STOCKAGING_H
#define MULIB_STOCKAGING_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_stockaging_bucket(const uint64_t *age,const uint32_t *qty,size_t n,const uint64_t *upper,size_t cuts,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STOCKAGING) && !defined(MULIB_STOCKAGING_IMPLEMENTED)
#define MULIB_STOCKAGING_IMPLEMENTED
int mulib_stockaging_bucket(const uint64_t *age,const uint32_t *qty,size_t n,const uint64_t *upper,size_t cuts,uint64_t *out){
    if(!age||!qty||!upper||!out||cuts==SIZE_MAX)return 0;
    for(size_t j=1;j<cuts;j++)if(upper[j]<=upper[j-1])return 0;
    for(size_t j=0;j<=cuts;j++)out[j]=0;
    for(size_t i=0;i<n;i++){
        size_t j=0;
        while(j<cuts&&age[i]>=upper[j])j++;
        if(qty[i]>UINT64_MAX-out[j])return 0;
        out[j]+=qty[i];
    }
    return 1;
}
#endif
