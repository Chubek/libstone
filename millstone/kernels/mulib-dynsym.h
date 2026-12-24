
/** @file mulib-dynsym.h
 * @brief Serialize ELF64 dynamic symbol entry.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DYNSYM_H
#define MULIB_DYNSYM_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dynsym_encode(unsigned char *p,size_t n,uint32_t name,unsigned char info,unsigned char other,uint16_t shndx,uint64_t value,uint64_t size){if(!p||n<24)return 0;uint64_t w=(uint64_t)name|((uint64_t)info<<32)|((uint64_t)other<<40)|((uint64_t)shndx<<48);uint64_t a[]={w,value,size};for(unsigned i=0;i<3;i++)for(unsigned j=0;j<8;j++)p[8*i+j]=(unsigned char)(a[i]>>(8*j));return 1;}
#ifdef __cplusplus
}
#endif
#endif
