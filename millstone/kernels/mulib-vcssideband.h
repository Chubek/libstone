/** @file mulib-vcssideband.h
 * @brief Git side-band multiplexing and demultiplexing.
 * Define MULIB_IMPL_VCSSIDEBAND and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSSIDEBAND_H
#define MULIB_VCSSIDEBAND_H
#include "mulib-vcsprotocol.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcssideband_write(unsigned,const void *,size_t,mulib_buffer_t *);
int mulib_vcssideband_read(const void *,size_t,mulib_vcsprotocol_line_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSSIDEBAND) && !defined(MULIB_VCSSIDEBAND_IMPLEMENTED)
#define MULIB_VCSSIDEBAND_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcssideband_write(unsigned channel,const void *data,size_t n,mulib_buffer_t *out){
    const unsigned char *p=data;mulib_buffer_t b={0};int ok=1;if(channel<1||channel>3||(!p&&n)||!out)return 0;
    do{size_t k=n>65515?65515:n;mulib_buffer_t tmp={0};ok=mv_byte(&tmp,channel)&&mulib_buffer_append(&tmp,p,k)&&mulib_vcsprotocol_packet(0,tmp.data,tmp.length,&b);mulib_buffer_free(&tmp);if(k)p+=k;n-=k;}while(ok&&n);
    return mv_finish(out,&b,ok);
}
typedef struct {mulib_vcsprotocol_line_fn fn;void *ctx;} mulib_vcssideband_ctx_;
static int mulib_vcssideband_cb_(void *ctx,unsigned kind,const unsigned char *p,size_t n){
    mulib_vcssideband_ctx_ *c=ctx;if(kind)return c->fn(c->ctx,kind+3,NULL,0);if(!n||p[0]<1||p[0]>3)return 0;return c->fn(c->ctx,p[0],p+1,n-1);
}
int mulib_vcssideband_read(const void *p,size_t n,mulib_vcsprotocol_line_fn visit,void *ctx){mulib_vcssideband_ctx_ c={visit,ctx};return visit&&mulib_vcsprotocol_visit(p,n,mulib_vcssideband_cb_,&c);}
#endif
