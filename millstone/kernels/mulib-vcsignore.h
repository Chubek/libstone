/** @file mulib-vcsignore.h
 * @brief Evaluate one gitignore rule file relative to its directory, last match wins. Caller supplies ancestor exclusion.
 * Define MULIB_IMPL_VCSIGNORE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSIGNORE_H
#define MULIB_VCSIGNORE_H
#include "mulib-wildmatch.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Returns 1 ignored, 0 included/unmatched, -1 invalid or budget exhausted. */
int mulib_vcsignore_match(const void *,size_t,const char *path,int is_dir,size_t budget);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSIGNORE) && !defined(MULIB_VCSIGNORE_IMPLEMENTED)
#define MULIB_VCSIGNORE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcsignore_match(const void *data,size_t n,const char *path,int is_dir,size_t budget){
    const char *p=data;if((!p&&n)||!path)return -1;
    size_t pos=0;int result=0;
    while(pos<n){
        const char *s=p+pos,*q=memchr(s,'\n',n-pos);size_t len=q?(size_t)(q-s):n-pos;pos+=len+(q!=NULL);
        if(len&&s[len-1]=='\r')len--;
        while(len&&s[len-1]==' '&&(len<2||s[len-2]!='\\'))len--;
        if(!len||*s=='#')continue;
        int negate=*s=='!';if(negate){s++;len--;}if(!len)continue;
        int dir=s[len-1]=='/';if(dir)len--;int anchored=len&&*s=='/';if(anchored){s++;len--;}
        if(!len||memchr(s,0,len))continue;
        char *pat=malloc(len+1);if(!pat)return -1;memcpy(pat,s,len);pat[len]=0;
        int slash=anchored||strchr(pat,'/')!=NULL,matched=0;
        size_t plen=strlen(path);char *copy=malloc(plen+1);if(!copy){free(pat);return -1;}memcpy(copy,path,plen+1);
        for(size_t i=0;i<=plen;i++)if(i==plen||copy[i]=='/'){
            if(dir&&i==plen&&!is_dir)break;
            char saved=copy[i];copy[i]=0;const char *base=slash?copy:strrchr(copy,'/');if(!slash)base=base?base+1:copy;
            int r=mulib_wildmatch(pat,base,1,budget);copy[i]=saved;
            if(r<0){free(copy);free(pat);return -1;}if(r){matched=1;break;}}
        free(copy);free(pat);if(matched)result=!negate;
    }return result;
}
#endif
