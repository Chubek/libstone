/** @file mulib-vcsalternates.h
 * @brief Parse newline-delimited objects/info/alternates paths relative to an object directory.
 * Define MULIB_IMPL_VCSALTERNATES and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSALTERNATES_H
#define MULIB_VCSALTERNATES_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsalternates_visit(const void *,size_t,const char *,int (*)(void *,const char *),void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSALTERNATES) && !defined(MULIB_VCSALTERNATES_IMPLEMENTED)
#define MULIB_VCSALTERNATES_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsalternates_visit(const void *data,size_t n,const char *dir,int (*visit)(void *,const char *),void *ctx){
    const char *p=data;if((!p&&n)||!dir||!visit)return 0;
    size_t pos=0;while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);size_t k=q?(size_t)(q-s):n-pos;pos+=k+(q!=NULL);
        if(!k)continue;
        if(memchr(s,0,k)||s[0]=='"')return 0;
        char *line=malloc(k+1);if(!line)return 0;memcpy(line,s,k);line[k]=0;
        char *path=line[0]=='/'?line:mv_join(dir,line);if(path!=line)free(line);
        if(!path)return 0;
        int ok=visit(ctx,path);free(path);if(!ok)return 0;
    }return 1;
}
#endif
