
/** @file mulib-linkdirty.h
 * @brief Propagate dirty state along dependent edges.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKDIRTY_H
#define MULIB_LINKDIRTY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objgraph.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkdirty_propagate(size_t n,const mulib_objedge *e,size_t ne,unsigned char *dirty){return mulib_objgraph_reach(n,e,ne,dirty);}
#ifdef __cplusplus
}
#endif
#endif
