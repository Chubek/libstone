
/** @file mulib-objfragment.h
 * @brief Fragment range validation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJFRAGMENT_H
#define MULIB_OBJFRAGMENT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objsection.h"
#include "mulib-binspan.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t section,offset,size;uint64_t align;} mulib_objfragment;
static inline int mulib_objfragment_valid(mulib_objfragment f,const mulib_objsection *s,size_t n){return s&&f.section<n&&mulib_binspan_range(s[f.section].size,f.offset,f.size)&&f.align&&!(f.align&(f.align-1));}
#ifdef __cplusplus
}
#endif
#endif
