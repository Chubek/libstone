
/** @file mulib-stringmerge.h
 * @brief Find a string suffix in a NUL-terminated string pool.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_STRINGMERGE_H
#define MULIB_STRINGMERGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_stringmerge_find(const char *p,size_t n,const char *s,size_t *off){if(!p||!s||!off)return 0;size_t z=strlen(s)+1;if(z>n)return 0;for(size_t i=0;i<=n-z;i++)if(!memcmp(p+i,s,z)){*off=i;return 1;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
