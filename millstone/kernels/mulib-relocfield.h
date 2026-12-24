
/** @file mulib-relocfield.h
 * @brief Checked endian scalar patch and scaling.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCFIELD_H
#define MULIB_RELOCFIELD_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-relocdesc.h"
#include "mulib-reloccheck.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_relocfield_apply(unsigned char *p,size_t n,mulib_relocdesc d,uint64_t v,int be){if(!p||n<d.width||!mulib_relocdesc_valid(d))return 0;if(d.scale){if(v&((UINT64_C(1)<<d.scale)-1))return 0;uint64_t u=v>>d.scale;if(d.sign&&(v>>63))u|=UINT64_MAX<<(64-d.scale);v=u;}if(!mulib_reloccheck_fit(v,d.bits,d.sign))return 0;uint64_t word=0,mask=UINT64_MAX>>(64-d.bits);for(unsigned i=0;i<d.width;i++)word|=(uint64_t)p[be?d.width-1-i:i]<<(8*i);word=(word&~(mask<<d.shift))|((v&mask)<<d.shift);for(unsigned i=0;i<d.width;i++)p[be?d.width-1-i:i]=(unsigned char)(word>>(8*i));return 1;}
#ifdef __cplusplus
}
#endif
#endif
