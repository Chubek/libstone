
/** @file mulib-lto.h
 * @brief Versioned callback for compiler-supplied LTO transformation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LTO_H
#define MULIB_LTO_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{unsigned abi;void *ctx;int (*compile)(void *,const mulib_binview *,size_t,void *);} mulib_lto;
static inline int mulib_lto_run(const mulib_lto *p,const mulib_binview *in,size_t n,void *output){return p&&p->abi==1&&p->compile&&(!n||in)&&p->compile(p->ctx,in,n,output)==0;}
#ifdef __cplusplus
}
#endif
#endif
