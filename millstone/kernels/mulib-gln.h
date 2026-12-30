/* Validate GS1 modulo-10 check digit and identifier length.
 * Define MULIB_IMPL_GLN in exactly one C translation unit.
 * See manual/mulib-gln.md for scope and ownership.
 */
#ifndef MULIB_GLN_H
#define MULIB_GLN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_gln_valid(const char *s,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GLN) && !defined(MULIB_GLN_IMPLEMENTED)
#define MULIB_GLN_IMPLEMENTED
int mulib_gln_valid(const char *s,size_t n) {
    if(!s||(n!=13))return 0;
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
