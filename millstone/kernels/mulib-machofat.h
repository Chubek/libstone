
/** @file mulib-machofat.h
 * @brief Read big-endian universal binary slice (fat32 or fat64).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_MACHOFAT_H
#define MULIB_MACHOFAT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_machofat_slice(const unsigned char *p,size_t n,size_t i,mulib_binview *v){if(!p||!v||n<8||memcmp(p,"\xca\xfe\xba",3)||(p[3]!=0xbe&&p[3]!=0xbf))return 0;unsigned wide=p[3]==0xbf;mulib_bincursor c={p,n,4};uint64_t count,o,z,k;size_t stride=wide?32:20;if(!mulib_bincursor_read(&c,4,1,&count)||i>=count||count>(n-8)/stride)return 0;c.i=8+i*stride+8;if(!mulib_bincursor_read(&c,wide?8:4,1,&o)||!mulib_bincursor_read(&c,wide?8:4,1,&z)||!mulib_bincursor_read(&c,4,1,&k)||k>=64||o% (UINT64_C(1)<<k)||o>n||z>n-o)return 0;v->p=p+(size_t)o;v->n=(size_t)z;return 1;}
#ifdef __cplusplus
}
#endif
#endif
