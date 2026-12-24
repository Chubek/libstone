
/** @file mulib-relax.h
 * @brief Bounded fixed-point relaxation callback.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELAX_H
#define MULIB_RELAX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_relax_run(int (*pass)(void *),void *ctx,size_t limit){if(!pass)return 0;while(limit--){int r=pass(ctx);if(r<=0)return r==0;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
