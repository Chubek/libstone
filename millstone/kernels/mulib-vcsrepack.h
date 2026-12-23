/** @file mulib-vcsrepack.h
 * @brief Build a non-delta compressed pack from verified ODB objects, SHA-1 or SHA-256.
 * Define MULIB_IMPL_VCSREPACK and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSREPACK_H
#define MULIB_VCSREPACK_H
#include "mulib-vcsodb.h"
#include "mulib-zlib.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsrepack(const mulib_vcsodb_t *,const mulib_vcsoid_t *,size_t,size_t max_object,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSREPACK) && !defined(MULIB_VCSREPACK_IMPLEMENTED)
#define MULIB_VCSREPACK_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsrepack(const mulib_vcsodb_t *db,const mulib_vcsoid_t *ids,size_t n,size_t max,mulib_buffer_t *out){
    mulib_buffer_t b={0};mulib_vcsoid_t hash;int ok=0;
    if(!db||!out||(!ids&&n)||n>UINT32_MAX)return 0;
    if(!mv_append(&b,"PACK")||!mv_put32(&b,2)||!mv_put32(&b,(uint32_t)n))goto done;
    for(size_t i=0;i<n;i++){mulib_buffer_t raw={0};unsigned type;if(!mulib_vcsodb_read(db,ids+i,max,&type,&raw)){mulib_buffer_free(&raw);goto done;}
        size_t x=raw.length>>4;int r=mv_byte(&b,type<<4|(unsigned)(raw.length&15)|(x?128:0));
        while(r&&x){unsigned c=(unsigned)(x&127);x>>=7;r=mv_byte(&b,c|(x?128:0));}
        r=r&&mulib_zlib_encode(raw.data,raw.length,&b);mulib_buffer_free(&raw);if(!r)goto done;}
    ok=mulib_vcsoid_hash(db->width,b.data,b.length,&hash)&&mulib_buffer_append(&b,hash.bytes,hash.length);
done:return mv_finish(out,&b,ok);
}
#endif
