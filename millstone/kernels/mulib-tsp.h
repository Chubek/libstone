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
