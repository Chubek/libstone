
/** @file mulib-linkoverlay.h
 * @brief Compute maximum VMA footprint and consecutive LMA offsets.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKOVERLAY_H
#define MULIB_LINKOVERLAY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkoverlay_layout(const uint64_t *size,size_t n,uint64_t base,uint64_t *lma,uint64_t *max){if((!size||!lma)&&n)return 0;if(!max)return 0;uint64_t v=base,m=0;for(size_t i=0;i<n;i++){if(size[i]>UINT64_MAX-v)return 0;v+=size[i];if(size[i]>m)m=size[i];}v=base;for(size_t i=0;i<n;i++){lma[i]=v;v+=size[i];}*max=m;return 1;}
#ifdef __cplusplus
}
#endif
#endif
