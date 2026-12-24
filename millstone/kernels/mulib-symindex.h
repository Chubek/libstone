
/** @file mulib-symindex.h
 * @brief Sorted name lookup.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMINDEX_H
#define MULIB_SYMINDEX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symindex_find(const char *const *a,size_t n,const char *key,size_t *r){if(!a||!key||!r)return 0;size_t l=0,h=n;while(l<h){size_t i=l+(h-l)/2;if(strcmp(a[i],key)<0)l=i+1;else h=i;}if(l==n||strcmp(a[l],key))return 0;*r=l;return 1;}
#ifdef __cplusplus
}
#endif
#endif
