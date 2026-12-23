/** @file mulib-vcssplitindex.h
 * @brief Decode link extension shared-index hash and EWAH delete/replace masks.
 * Define MULIB_IMPL_VCSSPLITINDEX and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSSPLITINDEX_H
#define MULIB_VCSSPLITINDEX_H
#include "mulib-vcsbitmap.h"
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcssplitindex_decode(const void *,size_t,unsigned,size_t max_bits,mulib_vcsoid_t *,mulib_buffer_t *deleted,mulib_buffer_t *replaced);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSSPLITINDEX) && !defined(MULIB_VCSSPLITINDEX_IMPLEMENTED)
#define MULIB_VCSSPLITINDEX_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcssplitindex_decode(const void *data,size_t n,unsigned w,size_t max,mulib_vcsoid_t *id,mulib_buffer_t *del,mulib_buffer_t *rep){
    const unsigned char *p=data;size_t a,b,bits;mulib_buffer_t x={0},y={0};int ok=0;
    if(!p||!id||!del||!rep||del==rep||(w!=20&&w!=32)||n<w)return 0;
    size_t dx=del->length,ry=rep->length;
    if(mulib_vcsbitmap_ewah(p+w,n-w,max,&a,&bits,&x)&&mulib_vcsbitmap_ewah(p+w+a,n-w-a,max,&b,&bits,&y)&&w+a+b==n&&mulib_buffer_append(del,x.data,x.length)&&mulib_buffer_append(rep,y.data,y.length)){
        memset(id,0,sizeof *id);id->length=w;memcpy(id->bytes,p,w);ok=1;}
    if(!ok){del->length=dx;rep->length=ry;}mulib_buffer_free(&x);mulib_buffer_free(&y);return ok;
}
#endif
