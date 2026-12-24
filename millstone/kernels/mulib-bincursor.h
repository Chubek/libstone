
/** @file mulib-bincursor.h
 * @brief Endian integer cursor.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINCURSOR_H
#define MULIB_BINCURSOR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binspan.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const unsigned char *p;size_t n,i;} mulib_bincursor;
static inline int mulib_bincursor_read(mulib_bincursor *c,unsigned n,int be,uint64_t *v){if(!c||!c->p||!v||!n||n>8||!mulib_binspan_range(c->n,c->i,n))return 0;*v=0;for(unsigned i=0;i<n;i++)*v|=(uint64_t)c->p[c->i+(be?n-1-i:i)]<<(8*i);c->i+=n;return 1;}
#ifdef __cplusplus
}
#endif
#endif
