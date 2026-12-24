
/** @file mulib-libresolve.h
 * @brief Construct a conventional static or shared library basename.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LIBRESOLVE_H
#define MULIB_LIBRESOLVE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_libresolve_name(const char *s,int shared,char *out,size_t n){if(!s||!*s||strchr(s,47)||!out)return 0;int k=snprintf(out,n,"lib%s.%s",s,shared?"so":"a");return k>=0&&(size_t)k<n;}
#ifdef __cplusplus
}
#endif
#endif
