/* Exact nonnegative proportional integer allocation with deterministic remainder distribution.
 * Define MULIB_IMPL_MONEY_ALLOCATE in exactly one C translation unit.
 * See manual/mulib-money-allocate.md for scope and ownership.
 */
#ifndef MULIB_MONEY_ALLOCATE_H
#define MULIB_MONEY_ALLOCATE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_money_allocate_split(uint32_t total,const uint32_t *weights,size_t n,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MONEY_ALLOCATE) && !defined(MULIB_MONEY_ALLOCATE_IMPLEMENTED)
#define MULIB_MONEY_ALLOCATE_IMPLEMENTED
int mulib_money_allocate_split(uint32_t total,const uint32_t *weights,size_t n,uint32_t *out) {
    if(!weights||!out||!n||n>UINT32_MAX)return 0;
    uint64_t sum=0;
    for(size_t i=0;i<n;i++)sum+=weights[i];
    if(!sum)return 0;
    uint32_t left=total;
    for(size_t i=0;i<n;i++){
        out[i]=(uint32_t)((uint64_t)total*weights[i]/sum);
        left-=out[i];
    }
    /* Largest remainder with stable input order; an entry gets at most one extra. */
    uint64_t prev=UINT64_MAX;
    size_t last=SIZE_MAX;
    while(left--){
        uint64_t best=0;
        size_t k=n;
        for(size_t i=0;i<n;i++){
            uint64_t r=(uint64_t)total*weights[i]%sum;
            if((r<prev||(r==prev&&last!=SIZE_MAX&&i>last))&&(k==n||r>best)){
                best=r;
                k=i;
            }
        }
        if(k==n)return 0;
        out[k]++;
        prev=best;
        last=k;
    }
    return 1;
}
#endif
