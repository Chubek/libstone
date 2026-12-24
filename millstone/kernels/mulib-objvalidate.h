
/** @file mulib-objvalidate.h
 * @brief Check relocation fields against section bounds.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJVALIDATE_H
#define MULIB_OBJVALIDATE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objmodel.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_objvalidate_fields(const mulib_objmodel *m,size_t (*width)(uint32_t)){if(!mulib_objmodel_valid(m)||!width)return 0;for(size_t i=0;i<m->nr;i++){const mulib_objreloc *r=m->relocs+i;size_t w=width(r->type);if(w==SIZE_MAX||w>m->sections[r->section].size-r->offset)return 0;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
