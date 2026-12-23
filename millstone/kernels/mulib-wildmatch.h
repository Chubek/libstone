/** @file mulib-wildmatch.h
 * @brief Bounded path-aware wildcard matching supporting bracket classes, escapes and globstar.
 * Define MULIB_IMPL_WILDMATCH and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_WILDMATCH_H
#define MULIB_WILDMATCH_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* pathname: ordinary * and ? cannot match slash. Returns -1 on budget exhaustion. */
int mulib_wildmatch(const char *pattern,const char *path,int pathname,size_t budget);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WILDMATCH) && !defined(MULIB_WILDMATCH_IMPLEMENTED)
#define MULIB_WILDMATCH_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
static int mulib_wildmatch_rec_(const char *p,const char *s,int path,size_t *budget,unsigned depth){
    if(depth>512||!*budget)return -1;
    (*budget)--;
    while(*p){
        if(!*budget)return -1;
        (*budget)--;
        if(*p=='*'){
            const char *start=p;while(*p=='*')p++;
            int deep=path&&p-start>=2;
            if(deep&&*p=='/'){int r=mulib_wildmatch_rec_(p+1,s,path,budget,depth+1);if(r)return r;}
            do{int r=mulib_wildmatch_rec_(p,s,path,budget,depth+1);if(r)return r;if(!*s||(path&&!deep&&*s=='/'))break;s++;}while(1);return 0;
        }
        if(!*s)return 0;
        if(*p=='?'){if(path&&*s=='/')return 0;p++;s++;continue;}
        if(*p=='['){if(path&&*s=='/')return 0;const char *q=p+1;int invert=*q=='!'||*q=='^',matched=0;if(invert)q++;
            if(*q==']'){matched=*s==']';q++;}
            while(*q&&*q!=']'){unsigned char a=(unsigned char)*q++;if(a=='\\'&&*q)a=(unsigned char)*q++;
                unsigned char z=a;if(*q=='-'&&q[1]&&q[1]!=']'){q++;z=(unsigned char)*q++;}if((unsigned char)*s>=a&&(unsigned char)*s<=z)matched=1;}
            if(*q==']'){if(matched==invert)return 0;p=q+1;s++;continue;}}
        if(*p=='\\'&&p[1])p++;
        if(*p++!=*s++)return 0;
    }return !*s;
}
int mulib_wildmatch(const char *p,const char *s,int path,size_t budget){if(!p||!s)return 0;return mulib_wildmatch_rec_(p,s,path,&budget,0);}
#endif
