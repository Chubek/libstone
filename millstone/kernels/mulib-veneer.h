
/** @file mulib-veneer.h
 * @brief AArch64 absolute veneer using x16 and literal load.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_VENEER_H
#define MULIB_VENEER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_veneer_aarch64(unsigned char *p,size_t n,uint64_t target){if(!p||n<16||target%4)return 0;const unsigned char ops[]={0x50,0,0,0x58,0,2,0x1f,0xd6};memcpy(p,ops,8);for(unsigned i=0;i<8;i++)p[8+i]=(unsigned char)(target>>(8*i));return 1;}
#ifdef __cplusplus
}
#endif
#endif
