/** @file mulib-sylk.h SYLK sparse-cell interchange profile, no spreadsheet formulas. */
#ifndef MULIB_SYLK_H
#define MULIB_SYLK_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_sylk_cell_fn)(void *user,uint32_t row,uint32_t column,int is_text,const char *value,size_t length);
/* Accepts ID, C (X,Y,K fields), E records. Coordinates are one-based; omitted
 * coordinates reuse previous values. Callback values are transient. */
int mulib_sylk_parse(const char *text,size_t length,mulib_sylk_cell_fn cell,void *user,size_t *error_offset);
/* Append one ID, cell, or E record to caller-owned data using the returned
 * malloc-owned text. Cell writer rejects unsupported characters/numbers. */
char *mulib_sylk_write_cell(uint32_t row,uint32_t column,int is_text,const char *value,size_t length);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SYLK) && !defined(MULIB_SYLK_IMPLEMENTED)
#define MULIB_SYLK_IMPLEMENTED
#include "mulib-strbuf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_sylk_num_(const char *s,size_t n) {
    size_t i=0,d=0;if(!n)return 0;
    if(s[i]=='+'||s[i]=='-')++i;
    while(i<n&&s[i]>='0'&&s[i]<='9'){++i;++d;}
    if(i<n&&s[i]=='.'){++i;while(i<n&&s[i]>='0'&&s[i]<='9'){++i;++d;}}
    if(!d)return 0;
    if(i<n&&(s[i]=='e'||s[i]=='E')){++i;if(i<n&&(s[i]=='+'||s[i]=='-'))++i;d=0;while(i<n&&s[i]>='0'&&s[i]<='9'){++i;++d;}if(!d)return 0;}
    return i==n;
}
static int mulib_sylk_coord_(const char *s,size_t n,uint32_t *v) {
    uint32_t a=0,d;size_t i; if(!n)return 0;
    for(i=0;i<n;++i){if(s[i]<'0'||s[i]>'9')return 0;d=(uint32_t)(s[i]-'0');if(a>(UINT32_MAX-d)/10u)return 0;a=a*10u+d;}
    if(!a)return 0;
    *v=a;return 1;
}
int mulib_sylk_parse(const char *s,size_t n,mulib_sylk_cell_fn cb,void *u,size_t *err) {
    size_t p=0,begin=0,end;uint32_t x=1,y=1;int header=0,done=0;mulib_strbuf_t val;
    if(err)*err=0;
    if(!s||!cb||n>16u*1024u*1024u)return 0;
    mulib_strbuf_init(&val);
    while(p<n) {
        int seen_x=0,seen_y=0,seen_k=0,istxt=0;
        begin=p;end=p;while(end<n&&s[end]!='\n'&&s[end]!='\r')++end;
        if(end==p){if(!done)goto fail;}
        else if(!header){
            if(end-p<2||s[p]!='I'||s[p+1]!='D'||(end-p>2&&s[p+2]!=';'))goto fail;
            header=1;
            p=end;
        }else if(done)goto fail;
        else if(end-p==1&&s[p]=='E'){done=1;p=end;}
        else if(s[p]=='C'&&p+1<end&&s[p+1]==';') {
            ++p;val.length=0;if(val.data)val.data[0]=0;
            while(p<end) {
                char kind;size_t a;
                if(s[p++]!=';'||p>=end)goto fail;
                kind=s[p++];a=p;
                if(kind=='K'&&p<end&&s[p]=='"') {
                    if(seen_k)goto fail;
                    seen_k=1;istxt=1;++p;
                    for(;;) {
                        char c;if(p>=end)goto fail;c=s[p++];
                        if(c=='"'){if(p<end&&s[p]=='"')++p;else break;}
                        if(c==';'){if(p>=end||s[p++]!=';')goto fail;}
                        if((unsigned char)c<32||!mulib_strbuf_putc(&val,c))goto fail;
                    }
                }else {
                    while(p<end&&s[p]!=';')++p;
                    if(kind=='X'&&!seen_x){seen_x=1;if(!mulib_sylk_coord_(s+a,p-a,&x))goto fail;}
                    else if(kind=='Y'&&!seen_y){seen_y=1;if(!mulib_sylk_coord_(s+a,p-a,&y))goto fail;}
                    else if(kind=='K'&&!seen_k){seen_k=1;if(!mulib_sylk_num_(s+a,p-a)||!mulib_strbuf_append_n(&val,s+a,p-a))goto fail;}
                    else goto fail;
                }
            }
            if(!seen_k||!cb(u,y,x,istxt,val.data?val.data:"",val.length))goto fail;
        }else goto fail;
        p=end;if(p<n&&s[p]=='\r')++p;if(p<n&&s[p]=='\n')++p;
    }
    mulib_strbuf_free(&val);return header&&done;
fail:if(err)*err=begin;mulib_strbuf_free(&val);return 0;
}
char *mulib_sylk_write_cell(uint32_t y,uint32_t x,int istxt,const char *s,size_t n) {
    mulib_strbuf_t b;char head[80];size_t i;int z;
    if(!s||!x||!y||n>16u*1024u*1024u||(!istxt&&!mulib_sylk_num_(s,n)))return NULL;
    mulib_strbuf_init(&b);z=snprintf(head,sizeof head,"C;Y%lu;X%lu;K",(unsigned long)y,(unsigned long)x);
    if(z<0||(size_t)z>=sizeof head||!mulib_strbuf_append_n(&b,head,(size_t)z))goto fail;
    if(istxt) {
        if(!mulib_strbuf_putc(&b,'"'))goto fail;
        for(i=0;i<n;++i){if((unsigned char)s[i]<32||(unsigned char)s[i]>=127)goto fail;if((s[i]==';'||s[i]=='"')&&!mulib_strbuf_putc(&b,s[i]))goto fail;if(!mulib_strbuf_putc(&b,s[i]))goto fail;}
        if(!mulib_strbuf_putc(&b,'"'))goto fail;
    }else if(!mulib_strbuf_append_n(&b,s,n))goto fail;
    if(!mulib_strbuf_putc(&b,'\n'))goto fail;
    return b.data;
fail:mulib_strbuf_free(&b);return NULL;
}
#ifdef __cplusplus
}
#endif
#endif
