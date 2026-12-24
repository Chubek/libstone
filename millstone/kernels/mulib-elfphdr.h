
/** @file mulib-elfphdr.h
 * @brief ELF64 little-endian program header serialization.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFPHDR_H
#define MULIB_ELFPHDR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objsegment.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfphdr_encode(unsigned char *p,size_t n,uint32_t type,mulib_objsegment s){if(!p||n<56||!mulib_objsegment_valid(s))return 0;uint64_t a[]={((uint64_t)s.flags<<32)|type,s.offset,s.address,s.address,s.filesz,s.memsz,s.align};for(unsigned i=0;i<7;i++)for(unsigned j=0;j<8;j++)p[8*i+j]=(unsigned char)(a[i]>>(8*j));return 1;}
#ifdef __cplusplus
}
#endif
#endif
