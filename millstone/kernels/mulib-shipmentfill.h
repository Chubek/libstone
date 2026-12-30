/* Compute item and order fill rates for supplied ordered and delivered quantities.
 * Define MULIB_IMPL_SHIPMENTFILL in exactly one C translation unit.
 * See manual/mulib-shipmentfill.md for scope and ownership.
 */
#ifndef MULIB_SHIPMENTFILL_H
#define MULIB_SHIPMENTFILL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_shipmentfill_rate(const uint32_t *ordered,const uint32_t *delivered,size_t n,double *items,double *orders);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SHIPMENTFILL) && !defined(MULIB_SHIPMENTFILL_IMPLEMENTED)
#define MULIB_SHIPMENTFILL_IMPLEMENTED
int mulib_shipmentfill_rate(const uint32_t *ordered,const uint32_t *delivered,size_t n,double *items,double *orders){
    if(!ordered||!delivered||!n||n>UINT32_MAX||!items||!orders)return 0;
    uint64_t a=0,b=0;
    size_t full=0;
    for(size_t i=0;i<n;i++){
        if(delivered[i]>ordered[i])return 0;
        a+=ordered[i];
        b+=delivered[i];
        full+=ordered[i]==delivered[i];
    }
    if(!a)return 0;
    *items=(double)b/(double)a;
    *orders=(double)full/(double)n;
    return 1;
}
#endif
