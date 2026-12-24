
/** @file mulib-objatom.h
 * @brief Named fragment containment.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJATOM_H
#define MULIB_OBJATOM_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objfragment.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const char *name;mulib_objfragment fragment;unsigned flags;} mulib_objatom;
static inline int mulib_objatom_contains(const mulib_objatom *a,size_t sec,size_t off){return a&&a->fragment.section==sec&&off>=a->fragment.offset&&off-a->fragment.offset<a->fragment.size;}
#ifdef __cplusplus
}
#endif
#endif
