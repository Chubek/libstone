/** @file mulib-ldif.h RFC 2849 content-record profile; no URL fetching or changerecords. */
#ifndef MULIB_LDIF_H
#define MULIB_LDIF_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* record indexes start at zero. Borrowed attribute and binary value valid
 * only during callback. A callback returning zero stops with failure. */
typedef int (*mulib_ldif_field_fn)(void *user,size_t record,const char *attribute,size_t attribute_length,const unsigned char *value,size_t value_length);
int mulib_ldif_parse(const char *text,size_t length,mulib_ldif_field_fn field,void *user,size_t *error_offset);
/* malloc-owned NUL-terminated physical line, base64 if required. */
char *mulib_ldif_write_field(const char *attribute,const void *value,size_t length);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_LDIF) && !defined(MULIB_LDIF_IMPLEMENTED)
#define MULIB_LDIF_IMPLEMENTED
#include "mulib-base64.h"
#include "mulib-strbuf.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_ldif_name_(const char *s,size_t n) {
    size_t i=0;
    if(!n)return 0;
    if((s[0]>='a'&&s[0]<='z')||(s[0]>='A'&&s[0]<='Z')) {
        while(i<n&&s[i]!=';') {
            unsigned char c=(unsigned char)s[i++];
            if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
                 (c>='0'&&c<='9')||c=='-'))return 0;
        }
    } else {
        int dots=0;
        do {
            size_t start=i;
            while(i<n&&s[i]>='0'&&s[i]<='9')++i;
            if(i==start||(i-start>1&&s[start]=='0'))return 0;
            if(i==n||s[i]==';')break;
            if(s[i++]!='.')return 0;
            ++dots;
        } while(1);
        if(!dots)return 0;
    }
    while(i<n) {
        size_t start=++i; /* skip semicolon */
        while(i<n&&s[i]!=';') {
            unsigned char c=(unsigned char)s[i++];
            if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
                 (c>='0'&&c<='9')||c=='-'))return 0;
        }
        if(i==start)return 0;
    }
    return 1;
}
static int mulib_ldif_eq_(const char *s,size_t n,const char *t) {
    size_t i;if(n!=strlen(t))return 0;
    for(i=0;i<n;++i){char c=s[i];if(c>='A'&&c<='Z')c=(char)(c-'A'+'a');if(c!=t[i])return 0;}return 1;
}
static int mulib_ldif_plain_(const unsigned char *s,size_t n) {
    size_t i;if(n&&(s[0]==' '||s[0]==':'||s[0]=='<'||s[n-1]==' '))return 0;
    for(i=0;i<n;++i)if(!s[i]||s[i]=='\r'||s[i]=='\n'||s[i]>=128)return 0;
    return 1;
}
int mulib_ldif_parse(const char *s,size_t n,mulib_ldif_field_fn cb,void *u,size_t *err) {
    size_t p=0,record=0,begin=0,fields=0;int version=0;mulib_strbuf_t b;
    if(err)*err=0;
    if(!s||!cb||n>16u*1024u*1024u)return 0;
    mulib_strbuf_init(&b);
    while(p<n) {
        size_t e,a,i,decoded=0;unsigned char *v=NULL;const unsigned char *raw;size_t len;int base64=0;
        begin=p;
        b.length=0;if(b.data)b.data[0]=0;
        do {
            e=p;while(e<n&&s[e]!='\r'&&s[e]!='\n')++e;
            if(!mulib_strbuf_append_n(&b,s+p,e-p))goto fail;
            p=e;
            if(p<n&&s[p]=='\r'){++p;if(p>=n||s[p]!='\n')goto fail;}
            if(p<n&&s[p]=='\n')++p;
            if(p<n&&s[p]==' '){if(!b.length)goto fail;++p;}else break;
        }while(p<=n);
        if(!b.length){if(fields){++record;fields=0;}continue;}
        if(b.data[0]=='#')continue;
        for(a=0;a<b.length&&b.data[a]!=':';++a){}
        if(a==b.length||!mulib_ldif_name_(b.data,a))goto fail;
        i=a+1;
        if(i<b.length&&b.data[i]==':'){base64=1;++i;}
        else if(i<b.length&&b.data[i]=='<')goto fail;
        while(i<b.length&&b.data[i]==' ')++i;
        raw=(const unsigned char *)b.data+i;len=b.length-i;
        if(!record&&!fields&&!version&&mulib_ldif_eq_(b.data,a,"version")) {
            if(base64||len!=1||*raw!='1')goto fail;
            version=1;continue;
        }
        if(mulib_ldif_eq_(b.data,a,"changetype")||mulib_ldif_eq_(b.data,a,"control"))goto fail;
        if(!fields&&!mulib_ldif_eq_(b.data,a,"dn"))goto fail;
        if(fields&&mulib_ldif_eq_(b.data,a,"dn"))goto fail;
        if(base64) {
            v=(unsigned char *)malloc(len?len:1);if(!v)goto fail;
            if(!mulib_base64_decode((const char *)raw,len,v,len,&decoded)){free(v);goto fail;}
            raw=v;len=decoded;
        } else if(!mulib_ldif_plain_(raw,len))goto fail;
        if(!cb(u,record,b.data,a,raw,len)){free(v);goto fail;}
        free(v);++fields;
    }
    mulib_strbuf_free(&b);return 1;
fail: if(err)*err=begin;mulib_strbuf_free(&b);return 0;
}
char *mulib_ldif_write_field(const char *a,const void *p,size_t n) {
    const unsigned char *v=(const unsigned char *)p;mulib_strbuf_t b;char *enc=NULL;size_t cap;
    if(!a||!mulib_ldif_name_(a,strlen(a))||(!v&&n)||n>16u*1024u*1024u)return NULL;
    mulib_strbuf_init(&b);
    if(!mulib_strbuf_append(&b,a))goto fail;
    if(mulib_ldif_plain_(v,n)) {
        if(!mulib_strbuf_append(&b,": ")||!mulib_strbuf_append_n(&b,n?(const char *)v:"",n))goto fail;
    }else{
        cap=4*((n+2)/3)+1;enc=(char *)malloc(cap);if(!enc)goto fail;
        if(!mulib_base64_encode(v,n,enc,cap)||!mulib_strbuf_append(&b,":: ")||!mulib_strbuf_append(&b,enc))goto fail;
    }
    if(!mulib_strbuf_putc(&b,'\n'))goto fail;
    free(enc);return b.data;
fail:free(enc);mulib_strbuf_free(&b);return NULL;
}
#ifdef __cplusplus
}
#endif
#endif
