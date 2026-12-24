
/** @file mulib-linktls.h
 * @brief Layout static TLS blocks with alignment.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKTLS_H
#define MULIB_LINKTLS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binlayout.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linktls_layout(mulib_binlayout *a,size_t n,uint64_t *end){return mulib_binlayout_plan(a,n,0,end);}
#ifdef __cplusplus
}
#endif
#endif
