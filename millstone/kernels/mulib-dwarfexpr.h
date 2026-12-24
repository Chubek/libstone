
/** @file mulib-dwarfexpr.h
 * @brief Evaluate bounded DWARF literal, constu, plus, minus and stack-value subset.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DWARFEXPR_H
#define MULIB_DWARFEXPR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-leb128.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dwarfexpr_eval(const unsigned char *p,size_t n,uint64_t *out){if(!p||!out)return 0;uint64_t stack[64];size_t sp=0,i=0;while(i<n){unsigned op=p[i++];if(op>=0x30&&op<=0x4f){if(sp==64)return 0;stack[sp++]=op-0x30;}else if(op==0x10){size_t z;uint64_t v;if(sp==64||!mulib_leb128_decode(p+i,n-i,&v,&z))return 0;i+=z;stack[sp++]=v;}else if(op==0x22||op==0x1c){if(sp<2)return 0;uint64_t v=stack[--sp];if(op==0x22)stack[sp-1]+=v;else stack[sp-1]-=v;}else if(op!=0x9f)return 0;}if(sp!=1)return 0;*out=stack[0];return 1;}
#ifdef __cplusplus
}
#endif
#endif
