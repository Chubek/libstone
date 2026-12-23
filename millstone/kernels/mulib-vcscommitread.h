/** @file mulib-vcscommitread.h
 * @brief Commit header/message decoding with continuation lines and typed tree/parent traversal.
 * Define MULIB_IMPL_VCSCOMMITREAD and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSCOMMITREAD_H
#define MULIB_VCSCOMMITREAD_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcscommitread_fn)(void *,const char *name,size_t name_length,const char *value,size_t value_length);
int mulib_vcscommitread(const void *,size_t,mulib_vcscommitread_fn,void *,size_t *message_offset);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSCOMMITREAD) && !defined(MULIB_VCSCOMMITREAD_IMPLEMENTED)
#define MULIB_VCSCOMMITREAD_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcscommitread(const void *data,size_t n,mulib_vcscommitread_fn visit,void *ctx,size_t *message){
    const char *p=data;if(!p||!visit||!message)return 0;size_t pos=0;int tree=0;
    while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);if(!q)return 0;
        size_t len=(size_t)(q-s);pos+=len+1;if(!len){if(!tree)return 0;*message=pos;return 1;}
        const char *space=memchr(s,' ',len);if(!space||space==s||memchr(s,0,len))return 0;
        while(pos<n&&p[pos]==' '){q=memchr(p+pos,'\n',n-pos);if(!q||memchr(p+pos,0,(size_t)(q-p-pos)))return 0;pos=(size_t)(q+1-p);}
        size_t key=(size_t)(space-s),value=(size_t)(q-space-1);
        if(key==4&&!memcmp(s,"tree",4)){mulib_vcsoid_t id;if(tree||!mulib_vcsoid_parse(space+1,value,&id))return 0;tree=1;}
        if(key==6&&!memcmp(s,"parent",6)){mulib_vcsoid_t id;if(!mulib_vcsoid_parse(space+1,value,&id))return 0;}
        if(!visit(ctx,s,key,space+1,value))return 0;
    }return 0;
}
#endif
