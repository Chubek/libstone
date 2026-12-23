/** @file mulib-vcsoid.h
 * @brief Raw SHA-1/SHA-256 object IDs and hash/hex conversion (SHA-1 compatibility only).
 * Define MULIB_IMPL_VCSOID and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSOID_H
#define MULIB_VCSOID_H
#include "mulib-sha.h"
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { unsigned char bytes[32]; unsigned length; } mulib_vcsoid_t;
int mulib_vcsoid_hash(unsigned width,const void *,size_t,mulib_vcsoid_t *);
int mulib_vcsoid_parse(const char *,size_t,mulib_vcsoid_t *);
int mulib_vcsoid_format(const mulib_vcsoid_t *,char out[65]);
int mulib_vcsoid_equal(const mulib_vcsoid_t *,const mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSOID) && !defined(MULIB_VCSOID_IMPLEMENTED)
#define MULIB_VCSOID_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
static int mulib_vcsoid_digit_(unsigned char c) {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
int mulib_vcsoid_hash(unsigned w,const void *p,size_t n,mulib_vcsoid_t *out) {
    mulib_vcsoid_t id={{0},w};
    if(!out||(w!=20&&w!=32)||(!p&&n)||!mulib_sha(w==20?MULIB_SHA1:MULIB_SHA256,p,n,id.bytes,w))return 0;
    *out=id;return 1;
}
int mulib_vcsoid_parse(const char *p,size_t n,mulib_vcsoid_t *out) {
    mulib_vcsoid_t id={{0},(unsigned)(n/2)};
    if(!p||!out||(n!=40&&n!=64))return 0;
    for(size_t i=0;i<n/2;i++){int a=mulib_vcsoid_digit_(p[i*2]),b=mulib_vcsoid_digit_(p[i*2+1]);if(a<0||b<0)return 0;id.bytes[i]=(unsigned char)(a*16+b);}
    *out=id;return 1;
}
int mulib_vcsoid_format(const mulib_vcsoid_t *id,char out[65]) {
    const char *hex="0123456789abcdef";
    if(!id||!out||(id->length!=20&&id->length!=32))return 0;
    for(unsigned i=0;i<id->length;i++){out[2*i]=hex[id->bytes[i]>>4];out[2*i+1]=hex[id->bytes[i]&15];}
    out[2*id->length]=0;return 1;
}
int mulib_vcsoid_equal(const mulib_vcsoid_t *a,const mulib_vcsoid_t *b) {
    return a&&b&&(a->length==20||a->length==32)&&a->length==b->length&&!memcmp(a->bytes,b->bytes,a->length);
}
#endif
