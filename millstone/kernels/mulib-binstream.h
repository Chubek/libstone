
/** @file mulib-binstream.h
 * @brief Exact callback streaming.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_BINSTREAM_H
#define MULIB_BINSTREAM_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef size_t (*mulib_binstream_sink)(void *,const unsigned char *,size_t);
static inline int mulib_binstream_write(mulib_binstream_sink f,void *ctx,const unsigned char *p,size_t n){if(!f||(!p&&n))return 0;while(n){size_t k=f(ctx,p,n);if(!k||k>n)return 0;p+=k;n-=k;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
