/* Multi-capacity order batching with stable first fit. */
#ifndef MULIB_ORDERBATCH_H
#define MULIB_ORDERBATCH_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id,weight,volume,units;} mulib_orderbatch_order;
typedef struct {uint64_t weight,volume,units;} mulib_orderbatch_capacity;
static inline int mulib_orderbatch_plan(const mulib_orderbatch_order *a,size_t n,mulib_orderbatch_capacity limit,mulib_orderbatch_capacity *remaining,size_t cap,size_t *assignment,size_t *batches) {
    if(!a||!remaining||!assignment||!batches||!limit.weight||!limit.volume||!limit.units)return 0;
    for(size_t i=0;i<n;i++){
        if(!a[i].id||!a[i].units||a[i].weight>limit.weight||a[i].volume>limit.volume||a[i].units>limit.units)return 0;
        for(size_t j=0;j<i;j++)if(a[i].id==a[j].id)return 0;
    }
    size_t k=0;
    for(size_t i=0;i<n;i++){
        size_t j=0;
        while(j<k&&(a[i].weight>remaining[j].weight||a[i].volume>remaining[j].volume||a[i].units>remaining[j].units))j++;
        if(j==k){if(k==cap)return 0;remaining[k++]=limit;}
        remaining[j].weight-=a[i].weight;remaining[j].volume-=a[i].volume;remaining[j].units-=a[i].units;assignment[i]=j;
    }
    *batches=k;return 1;
}
#endif /* MULIB_ORDERBATCH_H */
