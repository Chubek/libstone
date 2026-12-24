
/** @file mulib-symintern.h
 * @brief Symbol interning.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMINTERN_H
#define MULIB_SYMINTERN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-strtab.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symintern_add(mulib_strtab *t,const char *s,size_t *id){return s&&*s&&mulib_strtab_intern(t,s,id);}
#ifdef __cplusplus
}
#endif
#endif
