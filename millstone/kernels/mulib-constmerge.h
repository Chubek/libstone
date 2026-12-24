
/** @file mulib-constmerge.h
 * @brief Find an identical constant at an aligned pool offset.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_CONSTMERGE_H
#define MULIB_CONSTMERGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_constmerge_find(const unsigned char *p,size_t n,const unsigned char *v,size_t z,size_t align,size_t *off){if(!p||!v||!off||!align||(align&(align-1))||!z||z>n)return 0;for(size_t i=0;i<=n-z;){if(!memcmp(p+i,v,z)){*off=i;return 1;}if(align>n-z-i)break;i+=align;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
