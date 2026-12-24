
/** @file mulib-gnuhash.h
 * @brief GNU ELF symbol hash.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_GNUHASH_H
#define MULIB_GNUHASH_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline uint32_t mulib_gnuhash_hash(const char *s){uint32_t h=5381;if(!s)return 0;while(*s)h=h*33+(unsigned char)*s++;return h;}
#ifdef __cplusplus
}
#endif
#endif
