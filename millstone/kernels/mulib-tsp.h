/* Nearest-neighbor tour construction for a dense distance matrix.
 * Define MULIB_IMPL_TSP in exactly one C translation unit.
 * See manual/mulib-tsp.md for scope and ownership.
 */
#ifndef MULIB_TSP_H
#define MULIB_TSP_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_tsp_tour(const uint32_t *d,size_t n,size_t start,size_t *order,uint8_t *seen,uint64_t *cost);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TSP) && !defined(MULIB_TSP_IMPLEMENTED)
#define MULIB_TSP_IMPLEMENTED
int mulib_tsp_tour(const uint32_t *d,size_t n,size_t start,size_t *order,uint8_t *seen,uint64_t *cost){
    if(!d||!order||!seen||!cost||!n||start>=n||n>SIZE_MAX/n||n>UINT32_MAX)return 0;
    memset(seen,0,n);
    size_t v=start;
    order[0]=v;
    seen[v]=1;
    uint64_t sum=0;
    for(size_t i=1;i<n;i++){
        size_t k=n;
        for(size_t j=0;j<n;j++)if(!seen[j]&&(k==n||d[v*n+j]<d[v*n+k]))k=j;
        sum+=d[v*n+k];
        order[i]=k;
        seen[k]=1;
        v=k;
    }
    *cost=sum+d[v*n+start];
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_TSP_EXT_H
#define MULIB_TSP_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Bounded symmetric 2-opt improvement; accepts a valid permutation. */
static inline int mulib_tsp_twoopt(const uint32_t *d,size_t n,size_t *order,size_t passes,uint64_t *cost) {
    if(!d||!order||!cost||!n||n>UINT32_MAX||n>SIZE_MAX/n)return 0;
    for(size_t i=0;i<n;i++){
        if(order[i]>=n)return 0;
        for(size_t j=0;j<i;j++)if(order[i]==order[j]||d[i*n+j]!=d[j*n+i])return 0;
    }
    for(size_t pass=0;pass<passes;pass++){
        int changed=0;
        for(size_t i=1;i<n;i++)for(size_t j=i+1;j<n;j++){
            size_t a=order[i-1],b=order[i],c=order[j],e=order[(j+1)%n];
            uint64_t old=(uint64_t)d[a*n+b]+d[c*n+e],next=(uint64_t)d[a*n+c]+d[b*n+e];
            if(next<old){for(size_t l=i,r=j;l<r;l++,r--){size_t t=order[l];order[l]=order[r];order[r]=t;}changed=1;}
        }
        if(!changed)break;
    }
    uint64_t sum=0;for(size_t i=0;i<n;i++)sum+=d[order[i]*n+order[(i+1)%n]];
    *cost=sum;return 1;
}
#endif /* MULIB_TSP_EXT_H */
