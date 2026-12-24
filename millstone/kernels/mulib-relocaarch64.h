
/** @file mulib-relocaarch64.h
 * @brief Selected ELF scalar relocations (unsupported type rejected).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCAARCH64_H
#define MULIB_RELOCAARCH64_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-relocfield.h"
#include "mulib-relocexpr.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_relocaarch64_apply(unsigned char *p,size_t n,uint32_t t,uint64_t s,int64_t a,uint64_t place){if(t==0)return 1;mulib_relocdesc d={0,0,0,0,0,0};switch(t){case 257:d.kind=0;d.width=8;d.bits=64;d.sign=0;break;case 258:d.kind=0;d.width=4;d.bits=32;d.sign=0;break;case 260:d.kind=1;d.width=8;d.bits=64;d.sign=1;break;case 261:d.kind=1;d.width=4;d.bits=32;d.sign=1;break;case 282:case 283:d.kind=1;d.width=4;d.bits=26;d.sign=1;d.scale=2;break;default:return 0;}uint64_t v;return mulib_relocexpr_eval(d.kind,s,a,place,0,&v)&&mulib_relocfield_apply(p,n,d,v,0);}
#ifdef __cplusplus
}
#endif
#endif
