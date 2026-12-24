
/** @file mulib-dynreloc.h
 * @brief Serialize ELF64 RELA entries.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DYNRELOC_H
#define MULIB_DYNRELOC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dynreloc_encode(unsigned char *p,size_t n,uint64_t offset,uint32_t symbol,uint32_t type,int64_t addend){if(!p||n<24)return 0;uint64_t a[]={offset,((uint64_t)symbol<<32)|type,(uint64_t)addend};for(unsigned i=0;i<3;i++)for(unsigned j=0;j<8;j++)p[8*i+j]=(unsigned char)(a[i]>>(8*j));return 1;}
#ifdef __cplusplus
}
#endif
#endif
