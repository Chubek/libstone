
/** @file mulib-linkmap.h
 * @brief Emit a single deterministic map entry.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKMAP_H
#define MULIB_LINKMAP_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkmap_entry(FILE *f,const char *name,uint64_t addr,uint64_t size){return f&&name&&fprintf(f,"%016llx %016llx %s\n",(unsigned long long)addr,(unsigned long long)size,name)>=0;}
#ifdef __cplusplus
}
#endif
#endif
