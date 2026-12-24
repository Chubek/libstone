
/** @file mulib-symversion.h
 * @brief Explicit version matching.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMVERSION_H
#define MULIB_SYMVERSION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symversion_match(const char *req,const char *provided,int def){return provided?(req&&*req?!strcmp(req,provided):!!def):(!req||!*req);}
#ifdef __cplusplus
}
#endif
#endif
