/** @file mulib-similarity.h
 * @brief Byte histogram similarity score in basis points (order-insensitive).
 * Define MULIB_IMPL_SIMILARITY and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_SIMILARITY_H
#define MULIB_SIMILARITY_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
unsigned mulib_similarity_bytes(const void *,size_t,const void *,size_t);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SIMILARITY) && !defined(MULIB_SIMILARITY_IMPLEMENTED)
#define MULIB_SIMILARITY_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
unsigned mulib_similarity_bytes(const void *a,size_t n,const void *b,size_t m){
    const unsigned char *p=a,*q=b;size_t x[256]={0},y[256]={0},common=0;
    if((!p&&n)||(!q&&m))return 0;
    if(!n&&!m)return 10000;
    for(size_t i=0;i<n;i++)x[p[i]]++;
    for(size_t i=0;i<m;i++)y[q[i]]++;
    for(unsigned i=0;i<256;i++)common+=x[i]<y[i]?x[i]:y[i];
    return (unsigned)((long double)common*10000/(n>m?n:m));
}
#endif
