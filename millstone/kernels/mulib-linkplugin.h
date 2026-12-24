
/** @file mulib-linkplugin.h
 * @brief Versioned synchronous link extension callback.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKPLUGIN_H
#define MULIB_LINKPLUGIN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objmodel.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{unsigned abi;void *ctx;int (*link)(void *,const mulib_objmodel *,void *);} mulib_linkplugin;
static inline int mulib_linkplugin_invoke(const mulib_linkplugin *p,const mulib_objmodel *m,void *out){return p&&p->abi==1&&p->link&&mulib_objmodel_valid(m)&&p->link(p->ctx,m,out)==0;}
#ifdef __cplusplus
}
#endif
#endif
