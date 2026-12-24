
/** @file mulib-linkparallel.h
 * @brief Deterministically partition independent jobs among workers.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKPARALLEL_H
#define MULIB_LINKPARALLEL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkparallel_partition(size_t jobs,size_t workers,size_t worker,size_t *begin,size_t *end){if(!workers||worker>=workers||!begin||!end)return 0;size_t q=jobs/workers,r=jobs%workers;*begin=worker*q+(worker<r?worker:r);*end=*begin+q+(worker<r);return 1;}
#ifdef __cplusplus
}
#endif
#endif
