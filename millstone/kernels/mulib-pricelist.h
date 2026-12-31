/* Select latest effective versioned SKU price at a supplied instant.
 * Define MULIB_IMPL_PRICELIST in exactly one C translation unit.
 * See manual/mulib-pricelist.md for scope and ownership.
 */
#ifndef MULIB_PRICELIST_H
#define MULIB_PRICELIST_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t sku,version,from,until;uint32_t minor;} mulib_pricelist_price;
int mulib_pricelist_lookup(const mulib_pricelist_price *p,size_t n,uint64_t sku,uint64_t time,mulib_pricelist_price *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PRICELIST) && !defined(MULIB_PRICELIST_IMPLEMENTED)
#define MULIB_PRICELIST_IMPLEMENTED
int mulib_pricelist_lookup(const mulib_pricelist_price *p,size_t n,uint64_t sku,uint64_t time,mulib_pricelist_price *out){
    if(!p||!out)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(p[i].sku==sku&&p[i].from<=time&&time<p[i].until&&(k==n||p[i].version>p[k].version))k=i;
    if(k==n)return 0;
    for(size_t i=0;i<n;i++)if(p[i].sku==sku&&p[i].from<=time&&time<p[i].until&&p[i].version==p[k].version&&(p[i].minor!=p[k].minor||p[i].from!=p[k].from||p[i].until!=p[k].until))return 0;
    *out=p[k];
    return 1;
}
#endif
