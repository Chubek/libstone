
/** @file mulib-icf.h
 * @brief Find equal relocation-free code bodies (caller determines eligibility).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ICF_H
#define MULIB_ICF_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-binview.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_icf_equal(mulib_binview a,mulib_binview b){return a.n==b.n&&(!a.n||(a.p&&b.p&&!memcmp(a.p,b.p,a.n)));}
#ifdef __cplusplus
}
#endif
#endif
