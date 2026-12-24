
/** @file mulib-jitmemory.h
 * @brief Executable page state transition via caller platform callback.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_JITMEMORY_H
#define MULIB_JITMEMORY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_jitmemory_transition(unsigned *state,unsigned next,int (*protect)(void *,unsigned),void *ctx){if(!state||!protect||(*state!=1&&*state!=2)||next!=2||*state!=1)return 0;if(!protect(ctx,next))return 0;*state=next;return 1;}
#ifdef __cplusplus
}
#endif
#endif
