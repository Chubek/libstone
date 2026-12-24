
/** @file mulib-codeview.h
 * @brief Read length-prefixed CodeView record and kind.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_CODEVIEW_H
#define MULIB_CODEVIEW_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_codeview_next(mulib_bincursor *c,uint16_t *kind,mulib_binview *payload){if(!c||!kind||!payload)return 0;mulib_bincursor t=*c;uint64_t z,k;if(!mulib_bincursor_read(&t,2,0,&z)||z<2||z>t.n-t.i||!mulib_bincursor_read(&t,2,0,&k))return 0;*kind=(uint16_t)k;payload->p=t.p+t.i;payload->n=(size_t)z-2;t.i+=payload->n;*c=t;return 1;}
#ifdef __cplusplus
}
#endif
#endif
