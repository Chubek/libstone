
/** @file mulib-linkslots.h
 * @brief Fit incremental content into an existing address reservation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKSLOTS_H
#define MULIB_LINKSLOTS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkslots_fit(uint64_t base,uint64_t reserved,uint64_t size,uint64_t align){return align&&!(align&(align-1))&&!(base&(align-1))&&size<=reserved&&reserved<=UINT64_MAX-base;}
#ifdef __cplusplus
}
#endif
#endif
