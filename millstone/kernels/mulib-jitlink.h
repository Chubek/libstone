
/** @file mulib-jitlink.h
 * @brief Patch resolved AMD64 relocation fields in JIT image.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_JITLINK_H
#define MULIB_JITLINK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-relocamd64.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_jitlink_patch(unsigned char *p,size_t n,size_t off,uint64_t base,uint32_t type,uint64_t target,int64_t addend){if(!p||off>n||off>UINT64_MAX-base)return 0;return mulib_relocamd64_apply(p+off,n-off,type,target,addend,base+off);}
#ifdef __cplusplus
}
#endif
#endif
