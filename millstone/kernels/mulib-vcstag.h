/** @file mulib-vcstag.h
 * @brief Annotated tag header codec with borrowed tagger/message fields.
 * Define MULIB_IMPL_VCSTAG and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSTAG_H
#define MULIB_VCSTAG_H
#include "mulib-vcsobject.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { mulib_vcsoid_t object; unsigned type; const char *name,*tagger; size_t name_length,tagger_length; const unsigned char *message; size_t message_length; } mulib_vcstag_t;
int mulib_vcstag_parse(const void *,size_t,mulib_vcstag_t *);
int mulib_vcstag_encode(const mulib_vcstag_t *,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSTAG) && !defined(MULIB_VCSTAG_IMPLEMENTED)
#define MULIB_VCSTAG_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcstag_parse(const void *data,size_t n,mulib_vcstag_t *out) {
    const char *p=data,*q;size_t pos=0;mulib_vcstag_t t={0};int seen=0;
    if(!p||!out)return 0;
    while(pos<n){const char *s=p+pos;q=memchr(s,'\n',n-pos);if(!q)return 0;size_t k=(size_t)(q-s);pos+=k+1;
        if(!k){if((seen&7)!=7)return 0;t.message=(const unsigned char *)p+pos;t.message_length=n-pos;*out=t;return 1;}
        if(k>7&&!memcmp(s,"object ",7)){if((seen&1)||!mulib_vcsoid_parse(s+7,k-7,&t.object))return 0;seen|=1;}
        else if(k>5&&!memcmp(s,"type ",5)){if(seen&2)return 0;for(unsigned i=1;i<=4;i++)if(strlen(mulib_vcsobject_name(i))==k-5&&!memcmp(s+5,mulib_vcsobject_name(i),k-5))t.type=i;if(!t.type)return 0;seen|=2;}
        else if(k>4&&!memcmp(s,"tag ",4)){if(seen&4)return 0;t.name=s+4;t.name_length=k-4;seen|=4;}
        else if(k>7&&!memcmp(s,"tagger ",7)){if(seen&8)return 0;t.tagger=s+7;t.tagger_length=k-7;seen|=8;}
    }return 0;
}
int mulib_vcstag_encode(const mulib_vcstag_t *t,mulib_buffer_t *out) {
    mulib_buffer_t b={0};char id[65];const char *type;
    if(!t||!out||!mulib_vcsoid_format(&t->object,id)||!(type=mulib_vcsobject_name(t->type))||!t->name||!t->name_length||memchr(t->name,'\n',t->name_length)||memchr(t->name,0,t->name_length)||(t->tagger_length&&(!t->tagger||memchr(t->tagger,'\n',t->tagger_length)||memchr(t->tagger,0,t->tagger_length))))return 0;
    int ok=mv_append(&b,"object ")&&mv_append(&b,id)&&mv_append(&b,"\ntype ")&&mv_append(&b,type)&&mv_append(&b,"\ntag ")&&mulib_buffer_append(&b,t->name,t->name_length)&&mv_byte(&b,'\n');
    if(ok&&t->tagger_length)ok=mv_append(&b,"tagger ")&&mulib_buffer_append(&b,t->tagger,t->tagger_length)&&mv_byte(&b,'\n');
    return mv_finish(out,&b,ok&&mv_byte(&b,'\n')&&mulib_buffer_append(&b,t->message,t->message_length));
}
#endif
