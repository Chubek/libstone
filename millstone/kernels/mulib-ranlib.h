
/** @file mulib-ranlib.h
 * @brief Encode GNU 32-bit archive index from names and member offsets.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RANLIB_H
#define MULIB_RANLIB_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-arindex.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ranlib_write(unsigned char *p,size_t n,const char *const *names,const uint32_t *offs,size_t count,size_t *used){if(!p||!names||!offs||!used||count>UINT32_MAX||n<4||count>(n-4)/4)return 0;size_t z=4+4*count;for(size_t i=0;i<count;i++){if(!names[i])return 0;size_t k=strlen(names[i])+1;if(k>n-z)return 0;z+=k;}for(size_t i=0;i<=count;i++){uint32_t v=i?offs[i-1]:(uint32_t)count;for(unsigned j=0;j<4;j++)p[4*i+j]=(unsigned char)(v>>(24-8*j));}size_t a=4+4*count;for(size_t i=0;i<count;i++){size_t k=strlen(names[i])+1;memcpy(p+a,names[i],k);a+=k;}*used=z;return 1;}
#ifdef __cplusplus
}
#endif
#endif
