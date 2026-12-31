/* Validate currency codes and look up caller-supplied rational exchange rates.
 * Define MULIB_IMPL_CURRENCY in exactly one C translation unit.
 * See manual/mulib-currency.md for scope and ownership.
 */
#ifndef MULIB_CURRENCY_H
#define MULIB_CURRENCY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {char from[3],to[3];uint32_t numerator,denominator;} mulib_currency_rate;
int mulib_currency_find(const mulib_currency_rate *rates,size_t n,const char from[3],const char to[3],mulib_currency_rate *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CURRENCY) && !defined(MULIB_CURRENCY_IMPLEMENTED)
#define MULIB_CURRENCY_IMPLEMENTED
int mulib_currency_find(const mulib_currency_rate *rates,size_t n,const char from[3],const char to[3],mulib_currency_rate *out) {
    if((!rates&&n)||!from||!to||!out)return 0;
    for(size_t j=0;j<3;j++)if(from[j]<'A'||from[j]>'Z'||to[j]<'A'||to[j]>'Z')return 0;
    if(!memcmp(from,to,3)){
        memcpy(out->from,from,3);
        memcpy(out->to,to,3);
        out->numerator=out->denominator=1;
        return 1;
    }
    for(size_t i=0;i<n;i++)if(!memcmp(rates[i].from,from,3)&&!memcmp(rates[i].to,to,3)&&rates[i].numerator&&rates[i].denominator){
        *out=rates[i];
        return 1;
    }
    return 0;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_CURRENCY_EXT_H
#define MULIB_CURRENCY_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Rational conversion of minor units, rounded half-up without oversized product. */
static inline int mulib_currency_convert(uint64_t amount,mulib_currency_rate rate,uint64_t *out) {
    uint64_t q,r,whole;
    if(!out||!rate.numerator||!rate.denominator||!mulib_im_mul(amount/rate.denominator,rate.numerator,&whole))return 0;
    r=(amount%rate.denominator)*(uint64_t)rate.numerator;
    q=r/rate.denominator+(r%rate.denominator>=((uint64_t)rate.denominator+1)/2);
    return mulib_im_add(whole,q,out);
}
#endif /* MULIB_CURRENCY_EXT_H */
