
/** @file mulib-tlsdesc.h
 * @brief Serialize a 64-bit TLS descriptor pair.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_TLSDESC_H
#define MULIB_TLSDESC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_tlsdesc_encode(unsigned char *p,size_t n,uint64_t resolver,uint64_t arg){if(!p||n<16)return 0;for(unsigned i=0;i<8;i++){p[i]=(unsigned char)(resolver>>(8*i));p[8+i]=(unsigned char)(arg>>(8*i));}return 1;}
#ifdef __cplusplus
}
#endif
#endif
