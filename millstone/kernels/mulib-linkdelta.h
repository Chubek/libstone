
/** @file mulib-linkdelta.h
 * @brief Find next contiguous changed byte span in equal-length images.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKDELTA_H
#define MULIB_LINKDELTA_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkdelta_next(const unsigned char *a,const unsigned char *b,size_t n,size_t *cursor,size_t *off,size_t *len){if(!a||!b||!cursor||!off||!len||*cursor>n)return 0;size_t i=*cursor;while(i<n&&a[i]==b[i])i++;if(i==n){*cursor=i;return 0;}*off=i;while(i<n&&a[i]!=b[i])i++;*len=i-*off;*cursor=i;return 1;}
#ifdef __cplusplus
}
#endif
#endif
