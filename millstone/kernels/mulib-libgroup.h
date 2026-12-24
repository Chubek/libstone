
/** @file mulib-libgroup.h
 * @brief Iterate archive group callbacks to convergence with budget.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LIBGROUP_H
#define MULIB_LIBGROUP_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_libgroup_resolve(int (*scan)(void *),void *ctx,size_t limit){if(!scan)return 0;while(limit--){int r=scan(ctx);if(r<=0)return r==0;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
