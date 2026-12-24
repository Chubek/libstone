
/** @file mulib-symbinding.h
 * @brief Symbol precedence (undefined, weak, common, strong).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMBINDING_H
#define MULIB_SYMBINDING_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symbinding_choose(unsigned a,unsigned b){if(a>3||b>3||(a==3&&b==3))return -1;return b>a?1:0;}
#ifdef __cplusplus
}
#endif
#endif
