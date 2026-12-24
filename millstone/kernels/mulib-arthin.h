
/** @file mulib-arthin.h
 * @brief Detect GNU thin archive and resolve a safe relative member spelling.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ARTHIN_H
#define MULIB_ARTHIN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_arthin_path(const char *s){if(!s||!*s||*s==47)return 0;const char *p=s;while(*p){const char *e=strchr(p,47);size_t n=e?(size_t)(e-p):strlen(p);if(!n||(n==2&&p[0]==46&&p[1]==46))return 0;if(!e)return 1;p=e+1;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
