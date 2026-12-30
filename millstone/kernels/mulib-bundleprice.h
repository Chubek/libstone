/* Calculate repeated equal-item bundle price plus remainder.
 * Define MULIB_IMPL_BUNDLEPRICE in exactly one C translation unit.
 * See manual/mulib-bundleprice.md for scope and ownership.
 */
#ifndef MULIB_BUNDLEPRICE_H
#define MULIB_BUNDLEPRICE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_bundleprice_total(uint32_t qty,uint32_t bundle_qty,uint32_t bundle_price,uint32_t unit_price,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_BUNDLEPRICE) && !defined(MULIB_BUNDLEPRICE_IMPLEMENTED)
#define MULIB_BUNDLEPRICE_IMPLEMENTED
int mulib_bundleprice_total(uint32_t qty,uint32_t bundle_qty,uint32_t bundle_price,uint32_t unit_price,uint64_t *out){
    if(!bundle_qty||!out)return 0;
    uint64_t a=(uint64_t)(qty/bundle_qty)*bundle_price,b=(uint64_t)(qty%bundle_qty)*unit_price;
    if(a>UINT64_MAX-b)return 0;
    *out=a+b;
    return 1;
}
#endif
