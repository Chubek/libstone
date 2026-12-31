/* Validate GS1 modulo-10 check digit and identifier length.
 * Define MULIB_IMPL_GTIN in exactly one C translation unit.
 * See manual/mulib-gtin.md for scope and ownership.
 */
#ifndef MULIB_GTIN_H
#define MULIB_GTIN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_gtin_valid(const char *s,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GTIN) && !defined(MULIB_GTIN_IMPLEMENTED)
#define MULIB_GTIN_IMPLEMENTED
int mulib_gtin_valid(const char *s,size_t n) {
    if(!s||(n!=8&&n!=12&&n!=13&&n!=14))return 0;
    unsigned sum=0,w=1;
    for(size_t i=n;i>0;i--){
        unsigned char c=(unsigned char)s[i-1];
        if(c<'0'||c>'9')return 0;
        sum+=(c-'0')*w;
        w=4-w;
    }
    return sum%10==0;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_GTIN_EXT_H
#define MULIB_GTIN_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_gtin_check_digit(const char *digits,size_t n,char *out) {
    if(!digits||!out||!(n==7||n==11||n==12||n==13))return 0;
    unsigned sum=0,w=3;
    for(size_t i=n;i;i--){if(digits[i-1]<'0'||digits[i-1]>'9')return 0;sum+=(unsigned)(digits[i-1]-'0')*w;w=4-w;}
    *out=(char)('0'+(10-sum%10)%10);return 1;
}
#endif /* MULIB_GTIN_EXT_H */
