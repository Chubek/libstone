/* Cap a rational basis-point discount against a line and ceiling.
 * Define MULIB_IMPL_DISCOUNT in exactly one C translation unit.
 * See manual/mulib-discount.md for scope and ownership.
 */
#ifndef MULIB_DISCOUNT_H
#define MULIB_DISCOUNT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_discount_apply(uint32_t subtotal,uint32_t bp,uint32_t ceiling,uint32_t *adjustment,uint32_t *net);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DISCOUNT) && !defined(MULIB_DISCOUNT_IMPLEMENTED)
#define MULIB_DISCOUNT_IMPLEMENTED
int mulib_discount_apply(uint32_t subtotal,uint32_t bp,uint32_t ceiling,uint32_t *adjustment,uint32_t *net){
    if(!adjustment||!net||bp>10000)return 0;
    uint32_t d=(uint32_t)((uint64_t)subtotal*bp/10000);
    if(d>ceiling)d=ceiling;
    *adjustment=d;
    *net=subtotal-d;
    return 1;
}
#endif
