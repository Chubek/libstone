
/** @file mulib-soname.h
 * @brief Match a shared library basename with optional numeric suffix.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SONAME_H
#define MULIB_SONAME_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_soname_match(const char *base,const char *candidate){if(!base||!candidate)return 0;size_t n=strlen(base);if(strncmp(base,candidate,n))return 0;const char *p=candidate+n;if(!*p)return 1;while(*p){if(*p++!=46||*p<48||*p>57)return 0;while(*p>=48&&*p<=57)p++;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
