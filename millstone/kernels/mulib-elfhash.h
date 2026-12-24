
/** @file mulib-elfhash.h
 * @brief System V ELF symbol hash.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFHASH_H
#define MULIB_ELFHASH_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline uint32_t mulib_elfhash_hash(const char *s){uint32_t h=0,g;if(!s)return 0;while(*s){h=(h<<4)+(unsigned char)*s++;g=h&0xf0000000u;if(g)h^=g>>24;h&=~g;}return h;}
#ifdef __cplusplus
}
#endif
#endif
