/** @file mulib-vcsobject.h
 * @brief Canonical Git object framing and typed views.
 * Define MULIB_IMPL_VCSOBJECT and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSOBJECT_H
#define MULIB_VCSOBJECT_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum mulib_vcsobject_type { MULIB_VCS_COMMIT=1,MULIB_VCS_TREE,MULIB_VCS_BLOB,MULIB_VCS_TAG };
typedef struct { unsigned type; const unsigned char *data; size_t length; } mulib_vcsobject_view;
const char *mulib_vcsobject_name(unsigned);
int mulib_vcsobject_encode(unsigned,const void *,size_t,mulib_buffer_t *);
int mulib_vcsobject_parse(const void *,size_t,mulib_vcsobject_view *);
int mulib_vcsobject_id(unsigned,unsigned,const void *,size_t,mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSOBJECT) && !defined(MULIB_VCSOBJECT_IMPLEMENTED)
#define MULIB_VCSOBJECT_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
const char *mulib_vcsobject_name(unsigned type) {
    static const char *names[]={NULL,"commit","tree","blob","tag"};
    return type<=4?names[type]:NULL;
}
int mulib_vcsobject_encode(unsigned type,const void *p,size_t n,mulib_buffer_t *out) {
    const char *name=mulib_vcsobject_name(type);char hdr[64];mulib_buffer_t b={0};
    if(!name||!out||(!p&&n))return 0;
    int len=snprintf(hdr,sizeof hdr,"%s %zu",name,n);
    return mv_finish(out,&b,len>0&&(size_t)len<sizeof hdr&&mulib_buffer_append(&b,hdr,(size_t)len+1)&&mulib_buffer_append(&b,p,n));
}
int mulib_vcsobject_parse(const void *data,size_t n,mulib_vcsobject_view *out) {
    const unsigned char *p=data,*nul,*space;uint64_t len; unsigned type;
    if(!p||!n||!out||!(nul=memchr(p,0,n))||!(space=memchr(p,' ',(size_t)(nul-p))))return 0;
    for(type=1;type<=4;type++){const char *s=mulib_vcsobject_name(type);if(strlen(s)==(size_t)(space-p)&&!memcmp(p,s,strlen(s)))break;}
    if(type==5||!mv_decimal(space+1,(size_t)(nul-space-1),&len)||len!=n-(size_t)(nul+1-p)||(space[1]=='0'&&nul-space>2))return 0;
    out->type=type;out->data=nul+1;out->length=(size_t)len;return 1;
}
int mulib_vcsobject_id(unsigned w,unsigned type,const void *p,size_t n,mulib_vcsoid_t *out) {
    char hdr[64]; const char *name=mulib_vcsobject_name(type);mulib_sha_ctx c;
    mulib_vcsoid_t id={{0},w};
    if(!name||!out||(!p&&n)||(w!=20&&w!=32))return 0;
    int len=snprintf(hdr,sizeof hdr,"%s %zu",name,n);
    if(len<=0||(size_t)len>=sizeof hdr||!mulib_sha_init(&c,w==20?MULIB_SHA1:MULIB_SHA256)||!mulib_sha_update(&c,hdr,(size_t)len+1)||!mulib_sha_update(&c,p,n)||!mulib_sha_final(&c,id.bytes,w))return 0;
    *out=id;return 1;
}
#endif
