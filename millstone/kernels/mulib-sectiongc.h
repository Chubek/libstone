
/** @file mulib-sectiongc.h
 * @brief Mark sections reachable from supplied roots.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SECTIONGC_H
#define MULIB_SECTIONGC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objgraph.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sectiongc_mark(size_t n,const mulib_objedge *e,size_t ne,unsigned char *marked){return mulib_objgraph_reach(n,e,ne,marked);}
#ifdef __cplusplus
}
#endif
#endif
