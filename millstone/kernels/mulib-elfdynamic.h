
/** @file mulib-elfdynamic.h
 * @brief ELF64 dynamic entry serialization.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFDYNAMIC_H
#define MULIB_ELFDYNAMIC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfdynamic_encode(unsigned char *p,size_t n,int64_t tag,uint64_t value){if(!p||n<16)return 0;for(unsigned i=0;i<8;i++){p[i]=(unsigned char)((uint64_t)tag>>(8*i));p[8+i]=(unsigned char)(value>>(8*i));}return 1;}
#ifdef __cplusplus
}
#endif
#endif
