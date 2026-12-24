
/** @file mulib-relocamd64.h
 * @brief Selected ELF scalar relocations (unsupported type rejected).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCAMD64_H
#define MULIB_RELOCAMD64_H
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

static inline int mulib_relocamd64_apply(unsigned char *p,size_t n,uint32_t t,uint64_t s,int64_t a,uint64_t place){if(t==0)return 1;mulib_relocdesc d={0,0,0,0,0,0};switch(t){case 1:d.kind=0;d.width=8;d.bits=64;d.sign=0;break;case 2:d.kind=1;d.width=4;d.bits=32;d.sign=1;break;case 4:d.kind=1;d.width=4;d.bits=32;d.sign=1;break;case 10:d.kind=0;d.width=4;d.bits=32;d.sign=0;break;case 11:d.kind=0;d.width=4;d.bits=32;d.sign=1;break;case 24:d.kind=1;d.width=8;d.bits=64;d.sign=1;break;default:return 0;}uint64_t v;return mulib_relocexpr_eval(d.kind,s,a,place,0,&v)&&mulib_relocfield_apply(p,n,d,v,0);}
#ifdef __cplusplus
}
#endif
#endif
