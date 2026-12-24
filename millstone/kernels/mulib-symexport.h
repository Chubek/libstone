
/** @file mulib-symexport.h
 * @brief Filter defined externally visible symbols.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMEXPORT_H
#define MULIB_SYMEXPORT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objmodel.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symexport_visible(const mulib_objsymbol *s){return s&&(s->binding==1||s->binding==3)&&s->section!=SIZE_MAX&&(s->visibility==0||s->visibility==3);}
#ifdef __cplusplus
}
#endif
#endif
