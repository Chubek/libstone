/* Validate GS1 modulo-10 check digit and identifier length.
 * Define MULIB_IMPL_SSCC in exactly one C translation unit.
 * See manual/mulib-sscc.md for scope and ownership.
 */
#ifndef MULIB_SSCC_H
#define MULIB_SSCC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_sscc_valid(const char *s,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SSCC) && !defined(MULIB_SSCC_IMPLEMENTED)
#define MULIB_SSCC_IMPLEMENTED
int mulib_sscc_valid(const char *s,size_t n) {
    if(!s||(n!=18))return 0;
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
