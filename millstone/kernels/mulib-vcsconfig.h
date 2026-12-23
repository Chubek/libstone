/** @file mulib-vcsconfig.h
 * @brief Git configuration visitor for sections, subsections, keys and quoted/escaped values; no includes.
 * Define MULIB_IMPL_VCSCONFIG and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSCONFIG_H
#define MULIB_VCSCONFIG_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcsconfig_visit_fn)(void *,const char *section,const char *subsection,const char *key,const char *value);
int mulib_vcsconfig_parse(const void *,size_t,mulib_vcsconfig_visit_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSCONFIG) && !defined(MULIB_VCSCONFIG_IMPLEMENTED)
#define MULIB_VCSCONFIG_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>
static char *mulib_vcsconfig_trim_(char *s){while(isspace((unsigned char)*s))s++;size_t n=strlen(s);while(n&&isspace((unsigned char)s[n-1]))s[--n]=0;return s;}
int mulib_vcsconfig_parse(const void *data,size_t n,mulib_vcsconfig_visit_fn visit,void *ctx){
    const char *p=data;char section[256]="",sub[256]="";size_t pos=0;
    if((!p&&n)||!visit||(n&&memchr(p,0,n)))return 0;
    while(pos<n){
        char line[8192];size_t len=0;int more;
        do{const char *q=memchr(p+pos,'\n',n-pos);size_t k=q?(size_t)(q-p-pos):n-pos;if(k&&p[pos+k-1]=='\r')k--;more=k&&p[pos+k-1]=='\\'&&q;if(more)k--;if(k>=sizeof line-len)return 0;memcpy(line+len,p+pos,k);len+=k;pos=q?(size_t)(q-p)+1:n;}while(more&&pos<n);
        line[len]=0;char *s=mulib_vcsconfig_trim_(line);if(!*s||*s=='#'||*s==';')continue;
        if(*s=='['){char *end=strrchr(++s,']');if(!end)return 0;*end=0;s=mulib_vcsconfig_trim_(s);char *quote=strchr(s,'"');sub[0]=0;
            if(quote){*quote++=0;char *last=strrchr(quote,'"');if(!last||last[1]||last-quote>=256)return 0;*last=0;strcpy(sub,quote);}
            s=mulib_vcsconfig_trim_(s);if(!*s||strlen(s)>=sizeof section)return 0;strcpy(section,s);for(char *c=section;*c;c++)*c=(char)tolower((unsigned char)*c);continue;}
        if(!*section||!isalpha((unsigned char)*s))return 0;
        char *key=s;while(isalnum((unsigned char)*s)||*s=='-'){*s=(char)tolower((unsigned char)*s);s++;}
        char *end=s;while(isspace((unsigned char)*s))s++;
        if(!*s||*s=='#'||*s==';'){*end=0;if(!visit(ctx,section,sub,key,"true"))return 0;continue;}
        if(*s++!='=')return 0;
        *end=0;s=mulib_vcsconfig_trim_(s);char *value=s,*d=s;int quoted=0;size_t keep=0;
        while(*s){char c=*s++;if(c=='"'){quoted=!quoted;continue;}
            if(!quoted&&(c=='#'||c==';'))break;
            if(c=='\\'){c=*s++;if(!c)return 0;if(c=='n')c='\n';else if(c=='t')c='\t';else if(c=='b')c='\b';else if(c!='\\'&&c!='"')return 0;*d++=c;keep=(size_t)(d-value);}
            else{*d++=c;if(quoted||!isspace((unsigned char)c))keep=(size_t)(d-value);}}
        if(quoted)return 0;
        value[keep]=0;if(!visit(ctx,section,sub,key,value))return 0;
    }return 1;
}
#endif
