/* Normalize ASCII scanner input by removing trailing CR/LF and rejecting controls.
 * Define MULIB_IMPL_SCANNER in exactly one C translation unit.
 * See manual/mulib-scanner.md for scope and ownership.
 */
#ifndef MULIB_SCANNER_H
#define MULIB_SCANNER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_scanner_normalize(const char *s,size_t n,char *out,size_t cap,size_t *used);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SCANNER) && !defined(MULIB_SCANNER_IMPLEMENTED)
#define MULIB_SCANNER_IMPLEMENTED
int mulib_scanner_normalize(const char *s,size_t n,char *out,size_t cap,size_t *used){
    if(!s||!out||!used)return 0;
    while(n&&(s[n-1]=='\r'||s[n-1]=='\n'))n--;
    if(!n||n>=cap)return 0;
    for(size_t i=0;i<n;i++)if((unsigned char)s[i]<32||(unsigned char)s[i]>126)return 0;
    memcpy(out,s,n);
    out[n]=0;
    *used=n;
    return 1;
}
#endif
