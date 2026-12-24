
/** @file mulib-peexports.h
 * @brief Validate named export ordinal index.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_PEEXPORTS_H
#define MULIB_PEEXPORTS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_peexports_resolve(uint32_t base,uint32_t count,uint16_t index,uint32_t *ordinal){if(!ordinal||index>=count||index>UINT32_MAX-base)return 0;*ordinal=base+index;return 1;}
#ifdef __cplusplus
}
#endif
#endif
