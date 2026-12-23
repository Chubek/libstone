/** @file mulib-vcsbundle.h
 * @brief Git bundle v2/v3 header parsing and v2 header generation; pack payload remains borrowed.
 * Define MULIB_IMPL_VCSBUNDLE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSBUNDLE_H
#define MULIB_VCSBUNDLE_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcsbundle_line_fn)(void *,int kind,const mulib_vcsoid_t *,const char *,size_t);
int mulib_vcsbundle_parse(const void *,size_t,mulib_vcsbundle_line_fn,void *,size_t *pack_offset);
int mulib_vcsbundle_header(const mulib_vcsoid_t *,const char *const *,size_t,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSBUNDLE) && !defined(MULIB_VCSBUNDLE_IMPLEMENTED)
#define MULIB_VCSBUNDLE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsbundle_parse(const void *data,size_t n,mulib_vcsbundle_line_fn fn,void *ctx,size_t *pack){
    const char *p=data;if(!p||!fn||!pack||n<16)return 0;
    int v=!memcmp(p,"# v2 git bundle\n",16)?2:!memcmp(p,"# v3 git bundle\n",16)?3:0;if(!v||n<16)return 0;
    size_t pos=16;unsigned width=20;
    while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);if(!q)return 0;size_t k=(size_t)(q-s);pos+=k+1;
        if(!k){if(n-pos<4||memcmp(p+pos,"PACK",4))return 0;*pack=pos;return 1;}
        if(*s=='@'){if(v!=3)return 0;if(k==21&&!memcmp(s,"@object-format=sha256",21))width=32;else if(k==19&&!memcmp(s,"@object-format=sha1",19))width=20;
            if(!fn(ctx,2,NULL,s+1,k-1))return 0;
            continue;}
        int kind=*s=='-';if(kind){s++;k--;}
        const char *space=memchr(s,' ',k);mulib_vcsoid_t id;if(!space||!mulib_vcsoid_parse(s,(size_t)(space-s),&id)||id.length!=width||!fn(ctx,kind,&id,space+1,(size_t)(s+k-space-1)))return 0;
    }return 0;
}
int mulib_vcsbundle_header(const mulib_vcsoid_t *ids,const char *const *names,size_t n,mulib_buffer_t *out){
    mulib_buffer_t b={0};int ok=0;if(!out||(!ids&&n)||(!names&&n)||!mv_append(&b,"# v2 git bundle\n"))goto done;
    for(size_t i=0;i<n;i++){char hex[65];if(ids[i].length!=20||!mulib_vcsoid_format(ids+i,hex)||!names[i]||strpbrk(names[i],"\r\n ")||!mv_append(&b,hex)||!mv_byte(&b,' ')||!mv_append(&b,names[i])||!mv_byte(&b,'\n'))goto done;}ok=mv_byte(&b,'\n');
done:return mv_finish(out,&b,ok);
}
#endif
