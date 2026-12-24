
/** @file mulib-objmerge.h
 * @brief Rebase symbol and relocation indices for concatenation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJMERGE_H
#define MULIB_OBJMERGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objmodel.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_objmerge_rebase(mulib_objsymbol *s,size_t sn,mulib_objreloc *r,size_t rn,size_t sec,size_t sym){if((sn&&!s)||(rn&&!r))return 0;for(size_t i=0;i<sn;i++)if(s[i].section!=SIZE_MAX&&sec>=SIZE_MAX-s[i].section)return 0;for(size_t i=0;i<rn;i++)if(sec>SIZE_MAX-r[i].section||sym>SIZE_MAX-r[i].symbol)return 0;for(size_t i=0;i<sn;i++)if(s[i].section!=SIZE_MAX)s[i].section+=sec;for(size_t i=0;i<rn;i++){r[i].section+=sec;r[i].symbol+=sym;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
