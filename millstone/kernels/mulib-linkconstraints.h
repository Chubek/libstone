
/** @file mulib-linkconstraints.h
 * @brief Check address range, alignment and forbidden overlaps.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKCONSTRAINTS_H
#define MULIB_LINKCONSTRAINTS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkconstraints_check(uint64_t addr,uint64_t size,uint64_t align,uint64_t lo,uint64_t hi){return align&&!(align&(align-1))&&!(addr&(align-1))&&addr>=lo&&addr<=hi&&size<=hi-addr;}
#ifdef __cplusplus
}
#endif
#endif
