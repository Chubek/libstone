
/** @file mulib-binview.h
 * @brief Borrowed binary slices.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINVIEW_H
#define MULIB_BINVIEW_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binspan.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const unsigned char *p;size_t n;} mulib_binview;
static inline int mulib_binview_slice(mulib_binview v,size_t o,size_t n,mulib_binview *r){if(!r||!v.p||!mulib_binspan_range(v.n,o,n))return 0;r->p=v.p+o;r->n=n;return 1;}
#ifdef __cplusplus
}
#endif
#endif
