/* Choose highest qualifying quantity tier and compute extended price.
 * Define MULIB_IMPL_PRICEBREAK in exactly one C translation unit.
 * See manual/mulib-pricebreak.md for scope and ownership.
 */
#ifndef MULIB_PRICEBREAK_H
#define MULIB_PRICEBREAK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t min_qty,unit_price;} mulib_pricebreak_tier;
int mulib_pricebreak_total(const mulib_pricebreak_tier *t,size_t n,uint32_t qty,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PRICEBREAK) && !defined(MULIB_PRICEBREAK_IMPLEMENTED)
#define MULIB_PRICEBREAK_IMPLEMENTED
int mulib_pricebreak_total(const mulib_pricebreak_tier *t,size_t n,uint32_t qty,uint64_t *out){
    if(!t||!out||!qty)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(t[i].min_qty<=qty&&(k==n||t[i].min_qty>t[k].min_qty))k=i;
    if(k==n)return 0;
    for(size_t i=0;i<n;i++)if(t[i].min_qty==t[k].min_qty&&t[i].unit_price!=t[k].unit_price)return 0;
    *out=(uint64_t)qty*t[k].unit_price;
    return 1;
}
#endif
