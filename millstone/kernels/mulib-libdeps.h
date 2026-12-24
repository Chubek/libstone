
/** @file mulib-libdeps.h
 * @brief Transitive shared library dependency reachability.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LIBDEPS_H
#define MULIB_LIBDEPS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objgraph.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_libdeps_closure(size_t n,const mulib_objedge *e,size_t ne,unsigned char *roots){return mulib_objgraph_reach(n,e,ne,roots);}
#ifdef __cplusplus
}
#endif
#endif
