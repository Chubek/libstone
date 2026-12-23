/** @file mulib-vcssmarthttp.h
 * @brief Smart HTTP request construction through a caller-supplied HTTP/TLS exchange.
 * Define MULIB_IMPL_VCSSMARTHTTP and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSSMARTHTTP_H
#define MULIB_VCSSMARTHTTP_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcssmarthttp_exchange_fn)(void *,const char *method,const char *url,const char *content_type,const char *accept,const char *git_protocol,const void *,size_t,mulib_buffer_t *);
int mulib_vcssmarthttp_request(const char *base,int receive_pack,int discovery,int v2,const void *,size_t,mulib_vcssmarthttp_exchange_fn,void *,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSSMARTHTTP) && !defined(MULIB_VCSSMARTHTTP_IMPLEMENTED)
#define MULIB_VCSSMARTHTTP_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcssmarthttp_request(const char *base,int receive,int discovery,int v2,const void *p,size_t n,mulib_vcssmarthttp_exchange_fn fn,void *ctx,mulib_buffer_t *out){
    if(!base||!fn||!out||(!p&&n)||(discovery&&n)||(strncmp(base,"https://",8)&&strncmp(base,"http://",7))||strpbrk(base,"\r\n?#"))return 0;
    const char *service=receive?"git-receive-pack":"git-upload-pack";char path[80],content[80],accept[80];mulib_buffer_t url={0};
    snprintf(path,sizeof path,discovery?"/info/refs?service=%s":"/%s",service);snprintf(content,sizeof content,"application/x-%s-request",service);snprintf(accept,sizeof accept,"application/x-%s-%s",service,discovery?"advertisement":"result");
    size_t z=strlen(base);while(z&&base[z-1]=='/')z--;
    int ok=mulib_buffer_append(&url,base,z)&&mv_append(&url,path)&&mv_byte(&url,0)&&fn(ctx,discovery?"GET":"POST",(const char *)url.data,discovery?NULL:content,accept,v2?"version=2":NULL,p,n,out);mulib_buffer_free(&url);return ok;
}
#endif
