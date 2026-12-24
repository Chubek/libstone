
/** @file mulib-symresolve.h
 * @brief Resolve named globals by binding.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMRESOLVE_H
#define MULIB_SYMRESOLVE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objmodel.h"
#include "mulib-symbinding.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symresolve_find(const mulib_objsymbol *s,size_t n,const char *name,size_t *id){if((!s&&n)||!name||!id)return -1;size_t best=SIZE_MAX;for(size_t i=0;i<n;i++){if(!s[i].name||s[i].binding>3||strcmp(s[i].name,name))continue;if(best==SIZE_MAX)best=i;else{int k=mulib_symbinding_choose(s[best].binding,s[i].binding);if(k<0)return -1;if(k)best=i;}}if(best==SIZE_MAX)return 0;*id=best;return 1;}
#ifdef __cplusplus
}
#endif
#endif
