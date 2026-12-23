/** @file mulib-vcstree.h
 * @brief Git tree entry codec enforcing valid modes and canonical ordering.
 * Define MULIB_IMPL_VCSTREE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSTREE_H
#define MULIB_VCSTREE_H
#include "mulib-vcsobject.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { unsigned mode; const char *name; size_t name_length; mulib_vcsoid_t id; } mulib_vcstree_entry;
int mulib_vcstree_next(const void *,size_t,unsigned,size_t *,mulib_vcstree_entry *);
int mulib_vcstree_encode(const mulib_vcstree_entry *,size_t,unsigned,mulib_buffer_t *);
int mulib_vcstree_find(const void *,size_t,unsigned,const char *,mulib_vcstree_entry *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSTREE) && !defined(MULIB_VCSTREE_IMPLEMENTED)
#define MULIB_VCSTREE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
static int mulib_vcstree_mode_(unsigned m){return m==040000||m==0100644||m==0100755||m==0120000||m==0160000;}
static int mulib_vcstree_cmp_(const mulib_vcstree_entry *a,const mulib_vcstree_entry *b){
    size_t n=a->name_length<b->name_length?a->name_length:b->name_length;int c=memcmp(a->name,b->name,n);
    if(c)return c;
    if(a->name_length==b->name_length)return 0;
    unsigned x=a->name_length==n?(a->mode==040000?'/':0):(unsigned char)a->name[n];
    unsigned y=b->name_length==n?(b->mode==040000?'/':0):(unsigned char)b->name[n];
    return (x>y)-(x<y);
}
int mulib_vcstree_next(const void *data,size_t n,unsigned w,size_t *pos,mulib_vcstree_entry *out) {
    const unsigned char *p=data,*nul;size_t i;unsigned mode=0;mulib_vcstree_entry e;
    if(!p||!pos||!out||*pos>=n||(w!=20&&w!=32))return 0;
    i=*pos;size_t start=i;while(i<n&&p[i]>='0'&&p[i]<='7'&&i-start<6){mode=(mode<<3)|(p[i++]-'0');}
    if(i==start||i==n||p[i++]!=' '||!mulib_vcstree_mode_(mode)||!(nul=memchr(p+i,0,n-i))||n-(size_t)(nul+1-p)<w||!mv_path_component((const char *)p+i,(size_t)(nul-p-i)))return 0;
    memset(&e,0,sizeof e);e.mode=mode;e.name=(const char *)p+i;e.name_length=(size_t)(nul-p-i);e.id.length=w;memcpy(e.id.bytes,nul+1,w);
    *pos=(size_t)(nul+1-p)+w;*out=e;return 1;
}
int mulib_vcstree_encode(const mulib_vcstree_entry *e,size_t n,unsigned w,mulib_buffer_t *out) {
    mulib_buffer_t b={0};int ok=0;
    if(!out||(!e&&n)||(w!=20&&w!=32))return 0;
    for(size_t i=0;i<n;i++){char m[12];int len;
        if(!e[i].name||!mv_path_component(e[i].name,e[i].name_length)||!mulib_vcstree_mode_(e[i].mode)||e[i].id.length!=w||(i&&mulib_vcstree_cmp_(&e[i-1],&e[i])>=0))goto done;
        len=snprintf(m,sizeof m,"%o ",e[i].mode);
        if(len<=0||(size_t)len>=sizeof m||!mulib_buffer_append(&b,m,(size_t)len)||!mulib_buffer_append(&b,e[i].name,e[i].name_length)||!mv_byte(&b,0)||!mulib_buffer_append(&b,e[i].id.bytes,w))goto done;
    }ok=1;
done:return mv_finish(out,&b,ok);
}
int mulib_vcstree_find(const void *p,size_t n,unsigned w,const char *name,mulib_vcstree_entry *out) {
    size_t pos=0;mulib_vcstree_entry e;if(!name||!out)return 0;size_t len=strlen(name);
    while(pos<n&&mulib_vcstree_next(p,n,w,&pos,&e)){if(e.name_length==len&&!memcmp(e.name,name,len)){*out=e;return 1;}}return 0;
}
#endif
