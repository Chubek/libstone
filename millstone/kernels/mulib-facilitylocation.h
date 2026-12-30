/* Exact single-facility selection with weighted distances and opening costs.
 * Define MULIB_IMPL_FACILITYLOCATION in exactly one C translation unit.
 * See manual/mulib-facilitylocation.md for scope and ownership.
 */
#ifndef MULIB_FACILITYLOCATION_H
#define MULIB_FACILITYLOCATION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_facilitylocation_choose(const uint32_t *dist,const uint32_t *demand,const uint64_t *opening,size_t facilities,size_t clients,size_t *best,uint64_t *total);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_FACILITYLOCATION) && !defined(MULIB_FACILITYLOCATION_IMPLEMENTED)
#define MULIB_FACILITYLOCATION_IMPLEMENTED
int mulib_facilitylocation_choose(const uint32_t *dist,const uint32_t *demand,const uint64_t *opening,size_t facilities,size_t clients,size_t *best,uint64_t *total){
    if(!dist||!demand||!opening||!facilities||!clients||facilities>SIZE_MAX/clients||!best||!total)return 0;
    size_t k=facilities;
    uint64_t v=0;
    for(size_t i=0;i<facilities;i++){
        uint64_t sum=opening[i];
        for(size_t j=0;j<clients;j++){
            uint64_t c=(uint64_t)dist[i*clients+j]*demand[j];
            if(c>UINT64_MAX-sum)return 0;
            sum+=c;
        }
        if(k==facilities||sum<v){
            v=sum;
            k=i;
        }
    }
    *best=k;
    *total=v;
    return 1;
}
#endif
