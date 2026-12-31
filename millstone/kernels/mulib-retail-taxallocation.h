/* Allocate invoice-level rounded tax by largest remainder. */
#ifndef MULIB_RETAIL_TAXALLOCATION_H
#define MULIB_RETAIL_TAXALLOCATION_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id,net;} mulib_retail_taxallocation_line;
typedef struct {uint64_t tax;uint16_t remainder;} mulib_retail_taxallocation_share;
static inline int mulib_retail_taxallocation_allocate(const mulib_retail_taxallocation_line *l,size_t n,uint32_t bp,mulib_retail_taxallocation_share *out,uint64_t *total) {
    if(!l||!out||!total||bp>10000)return 0;
    uint64_t base=0,rem=0;
    for(size_t i=0;i<n;i++){
        if(!l[i].id)return 0;
        for(size_t j=0;j<i;j++)if(l[i].id==l[j].id)return 0;
        uint64_t q=(l[i].net/10000)*bp+(l[i].net%10000)*bp/10000;
        uint64_t r=(l[i].net%10000)*bp%10000;
        if(!mulib_im_add(base,q,&base)||!mulib_im_add(rem,r,&rem))return 0;
    }
    uint64_t extra=rem/10000+(rem%10000>=5000),sum;
    if(!mulib_im_add(base,extra,&sum))return 0;
    for(size_t i=0;i<n;i++){
        out[i].tax=(l[i].net/10000)*bp+(l[i].net%10000)*bp/10000;
        out[i].remainder=(uint16_t)((l[i].net%10000)*bp%10000);
    }
    while(extra--){
        size_t k=n;
        for(size_t i=0;i<n;i++)if(out[i].remainder&&(k==n||out[i].remainder>out[k].remainder||(out[i].remainder==out[k].remainder&&l[i].id<l[k].id)))k=i;
        if(k==n)return 0;
        out[k].tax++;out[k].remainder=0;
    }
    *total=sum;return 1;
}
#endif /* MULIB_RETAIL_TAXALLOCATION_H */
