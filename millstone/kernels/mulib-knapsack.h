/* Exact value-only integer knapsack with bounded or unbounded multiplicity.
 * Define MULIB_IMPL_KNAPSACK in exactly one C translation unit.
 * See manual/mulib-knapsack.md for scope and ownership.
 */
#ifndef MULIB_KNAPSACK_H
#define MULIB_KNAPSACK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_knapsack_solve(const uint32_t *w,const uint32_t *v,const uint32_t *limit,size_t n,size_t capacity,uint64_t *dp,size_t len,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_KNAPSACK) && !defined(MULIB_KNAPSACK_IMPLEMENTED)
#define MULIB_KNAPSACK_IMPLEMENTED
int mulib_knapsack_solve(const uint32_t *w,const uint32_t *v,const uint32_t *limit,size_t n,size_t capacity,uint64_t *dp,size_t len,uint64_t *out){
    if(!w||!v||!dp||!out||capacity>=SIZE_MAX/sizeof *dp||len<=capacity)return 0;
    for(size_t i=0;i<n;i++)if(!w[i])return 0;
    memset(dp,0,(capacity+1)*sizeof *dp);
    for(size_t i=0;i<n;i++){
        if(limit){
            size_t k=limit[i];
            if(k>capacity/w[i])k=capacity/w[i];
            for(size_t j=0;j<k;j++)for(size_t c=capacity;c>=w[i];c--){
                if(dp[c-w[i]]>UINT64_MAX-v[i])return 0;
                uint64_t x=dp[c-w[i]]+v[i];
                if(x>dp[c])dp[c]=x;
            }
        }
        else for(size_t c=w[i];c<=capacity;c++){
            if(dp[c-w[i]]>UINT64_MAX-v[i])return 0;
            uint64_t x=dp[c-w[i]]+v[i];
            if(x>dp[c])dp[c]=x;
        }
    }
    *out=dp[capacity];
    return 1;
}
#endif
