/** @file mulib-vcspathspec.h
 * @brief Basic Git pathspec with literal, glob, top, icase and exclude magic.
 * Define MULIB_IMPL_VCSPATHSPEC and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSPATHSPEC_H
#define MULIB_VCSPATHSPEC_H
#include "mulib-wildmatch.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* One pathspec. Returns -1 for unsupported magic or match budget exhaustion. */
int mulib_vcspathspec_match(const char *,const char *,size_t,int *exclude);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSPATHSPEC) && !defined(MULIB_VCSPATHSPEC_IMPLEMENTED)
#define MULIB_VCSPATHSPEC_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>
int mulib_vcspathspec_match(const char *spec,const char *path,size_t budget,int *exclude){
    if(!spec||!path||!exclude)return -1;
    int literal=0,glob=0,icase=0;*exclude=0;
    if(!strncmp(spec,":(",2)){const char *p=spec+2,*end=strchr(p,')');if(!end)return -1;
        while(p<end){const char *q=memchr(p,',',(size_t)(end-p));if(!q)q=end;size_t n=(size_t)(q-p);
            if(n==7&&!memcmp(p,"literal",7))literal=1;else if(n==4&&!memcmp(p,"glob",4))glob=1;else if(n==5&&!memcmp(p,"icase",5))icase=1;else if(n==7&&!memcmp(p,"exclude",7))*exclude=1;else if(n!=3||memcmp(p,"top",3))return -1;p=q<end?q+1:end;}spec=end+1;
    }else if(!strncmp(spec,":!",2)||!strncmp(spec,":^",2)){*exclude=1;spec+=2;}else if(!strncmp(spec,":/",2))spec+=2;else if(*spec==':')return -1;
    if(literal&&glob)return -1;
    char *a=NULL,*b=NULL;if(icase){size_t x=strlen(spec),y=strlen(path);a=malloc(x+1);b=malloc(y+1);if(!a||!b){free(a);free(b);return -1;}for(size_t i=0;i<=x;i++)a[i]=(char)tolower((unsigned char)spec[i]);for(size_t i=0;i<=y;i++)b[i]=(char)tolower((unsigned char)path[i]);spec=a;path=b;}
    size_t n=strlen(spec),m=strlen(path);int r=(!n||(m>=n&&!memcmp(spec,path,n)&&(m==n||path[n]=='/')))?1:literal?0:mulib_wildmatch(spec,path,glob,budget);
    free(a);free(b);return r;
}
#endif
