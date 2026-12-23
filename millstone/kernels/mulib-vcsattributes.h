/** @file mulib-vcsattributes.h
 * @brief Visit attributes from matching non-macro .gitattributes rules.
 * Define MULIB_IMPL_VCSATTRIBUTES and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSATTRIBUTES_H
#define MULIB_VCSATTRIBUTES_H
#include "mulib-wildmatch.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcsattributes_fn)(void *,const char *name,int state,const char *value);
int mulib_vcsattributes_visit(const void *,size_t,const char *,size_t,mulib_vcsattributes_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSATTRIBUTES) && !defined(MULIB_VCSATTRIBUTES_IMPLEMENTED)
#define MULIB_VCSATTRIBUTES_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcsattributes_visit(const void *data,size_t n,const char *path,size_t budget,mulib_vcsattributes_fn visit,void *ctx){
    const char *p=data;if((!p&&n)||!path||!visit)return 0;
    size_t pos=0;while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);size_t k=q?(size_t)(q-s):n-pos;pos+=k+(q!=NULL);if(k>=8192||memchr(s,0,k))return 0;
        char line[8192];memcpy(line,s,k);line[k]=0;char *r=line;while(*r==' '||*r=='\t')r++;if(!*r||*r=='#')continue;
        char *pat=r;while(*r&&*r!=' '&&*r!='\t')r++;if(!*r)continue;
        *r++=0;if(*pat=='!'||*pat=='"'||!strncmp(pat,"[attr]",6))return 0;
        int anchored=*pat=='/';if(anchored)pat++;
        const char *base=path;if(!anchored&&!strchr(pat,'/')){const char *z=strrchr(path,'/');if(z)base=z+1;}
        int match=mulib_wildmatch(pat,base,1,budget);if(match<0)return 0;if(!match)continue;
        while(*r){while(*r==' '||*r=='\t'||*r=='\r')r++;if(!*r)break;
            char *name=r;while(*r&&*r!=' '&&*r!='\t'&&*r!='\r')r++;if(*r)*r++=0;
            int state=1;char *value=NULL;if(*name=='-'||*name=='!'){state=*name++=='-'?0:-1;}else if((value=strchr(name,'='))){*value++=0;state=2;}
            if(!*name||!visit(ctx,name,state,value))return 0;}
    }return 1;
}
#endif
