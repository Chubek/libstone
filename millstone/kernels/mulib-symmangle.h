
/** @file mulib-symmangle.h
 * @brief Itanium source-name encoding without types.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMMANGLE_H
#define MULIB_SYMMANGLE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symmangle_name(const char *s,char *out,size_t cap){if(!s||!*s||!out)return 0;int n=snprintf(out,cap,"_Z%zu%s",strlen(s),s);return n>=0&&(size_t)n<cap;}
#ifdef __cplusplus
}
#endif
#endif
