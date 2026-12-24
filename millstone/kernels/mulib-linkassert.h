
/** @file mulib-linkassert.h
 * @brief Assert link-time numeric condition with diagnostic.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKASSERT_H
#define MULIB_LINKASSERT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkassert_check(int cond,const char *message,void (*diag)(void *,const char *),void *ctx){if(!cond&&diag)diag(ctx,message?message:"link assertion failed");return !!cond;}
#ifdef __cplusplus
}
#endif
#endif
