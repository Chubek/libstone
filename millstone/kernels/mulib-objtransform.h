
/** @file mulib-objtransform.h
 * @brief Remap section indices.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJTRANSFORM_H
#define MULIB_OBJTRANSFORM_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objmodel.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_objtransform_sections(mulib_objsymbol *s,size_t sn,mulib_objreloc *r,size_t rn,const size_t *map,size_t n){if((sn&&!s)||(rn&&!r)||(!map&&n))return 0;for(size_t i=0;i<sn;i++)if(s[i].section!=SIZE_MAX&&(s[i].section>=n||map[s[i].section]==SIZE_MAX))return 0;for(size_t i=0;i<rn;i++)if(r[i].section>=n||map[r[i].section]==SIZE_MAX)return 0;for(size_t i=0;i<sn;i++)if(s[i].section!=SIZE_MAX)s[i].section=map[s[i].section];for(size_t i=0;i<rn;i++)r[i].section=map[r[i].section];return 1;}
#ifdef __cplusplus
}
#endif
#endif
