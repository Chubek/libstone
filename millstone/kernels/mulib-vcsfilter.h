/** @file mulib-vcsfilter.h
 * @brief Binary-aware CRLF clean and LF-to-CRLF smudge transformations.
 * Define MULIB_IMPL_VCSFILTER and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSFILTER_H
#define MULIB_VCSFILTER_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsfilter_eol(const void *,size_t,int to_crlf,int auto_binary,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSFILTER) && !defined(MULIB_VCSFILTER_IMPLEMENTED)
#define MULIB_VCSFILTER_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsfilter_eol(const void *data,size_t n,int crlf,int automatic,mulib_buffer_t *out){
    const unsigned char *p=data;mulib_buffer_t b={0};if(!out||(!p&&n))return 0;
    if(automatic&&n&&memchr(p,0,n))return mulib_buffer_append(out,p,n);
    int ok=1;for(size_t i=0;i<n&&ok;i++){if(!crlf&&p[i]=='\r'&&i+1<n&&p[i+1]=='\n')continue;if(crlf&&p[i]=='\n'&&(!i||p[i-1]!='\r'))ok=mv_byte(&b,'\r');if(ok)ok=mv_byte(&b,p[i]);}
    return mv_finish(out,&b,ok);
}
#endif
