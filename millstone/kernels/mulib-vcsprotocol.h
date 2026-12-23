/** @file mulib-vcsprotocol.h
 * @brief Protocol pkt-line framing and protocol-v2 command request/capability advertisement handling.
 * Define MULIB_IMPL_VCSPROTOCOL and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSPROTOCOL_H
#define MULIB_VCSPROTOCOL_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcsprotocol_line_fn)(void *,unsigned kind,const unsigned char *,size_t);
int mulib_vcsprotocol_packet(unsigned,const void *,size_t,mulib_buffer_t *);
int mulib_vcsprotocol_visit(const void *,size_t,mulib_vcsprotocol_line_fn,void *);
int mulib_vcsprotocol_v2_request(const char *,const char *const *,size_t,const char *const *,size_t,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSPROTOCOL) && !defined(MULIB_VCSPROTOCOL_IMPLEMENTED)
#define MULIB_VCSPROTOCOL_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
static int mulib_vcsprotocol_hex_(unsigned char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
int mulib_vcsprotocol_packet(unsigned kind,const void *p,size_t n,mulib_buffer_t *out){
    if(!out||(!p&&n)||kind>3||(kind&&n)||n>65516)return 0;
    char hdr[5];unsigned z=kind?kind-1:(unsigned)n+4;
    snprintf(hdr,sizeof hdr,"%04x",z);mulib_buffer_t b={0};return mv_finish(out,&b,mulib_buffer_append(&b,hdr,4)&&mulib_buffer_append(&b,p,n));
}
int mulib_vcsprotocol_visit(const void *data,size_t n,mulib_vcsprotocol_line_fn visit,void *ctx){
    const unsigned char *p=data;if((!p&&n)||!visit)return 0;
    size_t i=0;while(i<n){if(n-i<4)return 0;unsigned size=0;for(unsigned j=0;j<4;j++){int x=mulib_vcsprotocol_hex_(p[i+j]);if(x<0)return 0;size=size*16+(unsigned)x;}i+=4;
        if(size<3){if(!visit(ctx,size+1,NULL,0))return 0;continue;}
        if(size<4||size>65520||size-4>n-i||!visit(ctx,0,p+i,size-4))return 0;
        i+=size-4;}return 1;
}
static int mulib_vcsprotocol_line_(mulib_buffer_t *b,const char *prefix,const char *s){
    mulib_buffer_t x={0};if(!s||strchr(s,'\n')||strchr(s,'\r'))return 0;
    int ok=mv_append(&x,prefix)&&mv_append(&x,s)&&mv_byte(&x,'\n')&&mulib_vcsprotocol_packet(0,x.data,x.length,b);mulib_buffer_free(&x);return ok;
}
int mulib_vcsprotocol_v2_request(const char *command,const char *const *caps,size_t nc,const char *const *args,size_t na,mulib_buffer_t *out){
    mulib_buffer_t b={0};int ok=0;if(!out||(!caps&&nc)||(!args&&na)||!command||!*command)return 0;
    if(!mulib_vcsprotocol_line_(&b,"command=",command))goto done;
    for(size_t i=0;i<nc;i++)if(!mulib_vcsprotocol_line_(&b,"",caps[i]))goto done;
    if(!mulib_vcsprotocol_packet(2,NULL,0,&b))goto done;
    for(size_t i=0;i<na;i++)if(!mulib_vcsprotocol_line_(&b,"",args[i]))goto done;
    ok=mulib_vcsprotocol_packet(1,NULL,0,&b);
done:return mv_finish(out,&b,ok);
}
#endif
