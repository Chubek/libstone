
/** @file mulib-implib.h
 * @brief Parse COFF short import object header and payload.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_IMPLIB_H
#define MULIB_IMPLIB_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_implib_parse(const unsigned char *p,size_t n,mulib_binview *symbol,mulib_binview *dll){if(!p||!symbol||!dll||n<20||p[0]||p[1]||p[2]!=255||p[3]!=255||p[4]||p[5])return 0;uint32_t z=(uint32_t)p[12]|(uint32_t)p[13]<<8|(uint32_t)p[14]<<16|(uint32_t)p[15]<<24;if(z>n-20)return 0;const unsigned char *a=p+20,*b=(const unsigned char *)memchr(a,0,z);if(!b)return 0;const unsigned char *c=(const unsigned char *)memchr(b+1,0,(size_t)(a+z-b-1));if(!c)return 0;symbol->p=a;symbol->n=(size_t)(b-a);dll->p=b+1;dll->n=(size_t)(c-b-1);return 1;}
#ifdef __cplusplus
}
#endif
#endif
