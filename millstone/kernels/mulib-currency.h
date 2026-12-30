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
    if(!rates||!from||!to||!out)return 0;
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
