
/** @file mulib-arindex.h
 * @brief GNU 32-bit archive symbol index lookup.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ARINDEX_H
#define MULIB_ARINDEX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_arindex_find(const unsigned char *p,size_t n,const char *key,uint32_t *off){if(!p||!key||!off||n<4)return 0;mulib_bincursor c={p,n,0};uint64_t count,v;if(!mulib_bincursor_read(&c,4,1,&count)||count>(n-4)/4)return 0;size_t pos=4+4*(size_t)count;for(size_t i=0;i<count;i++){const char *s=(const char *)p+pos;const char *z=(const char *)memchr(s,0,n-pos);if(!z||!mulib_bincursor_read(&c,4,1,&v))return 0;if(!strcmp(s,key)){*off=(uint32_t)v;return 1;}pos+=(size_t)(z-s)+1;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
