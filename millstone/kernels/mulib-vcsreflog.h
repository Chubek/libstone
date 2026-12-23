/** @file mulib-vcsreflog.h
 * @brief Reflog record parsing and canonical append encoding.
 * Define MULIB_IMPL_VCSREFLOG and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSREFLOG_H
#define MULIB_VCSREFLOG_H
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { mulib_vcsoid_t old_id,new_id;const char *identity,*message;size_t identity_length,message_length; } mulib_vcsreflog_entry;
int mulib_vcsreflog_parse(const void *,size_t,mulib_vcsreflog_entry *);
int mulib_vcsreflog_encode(const mulib_vcsreflog_entry *,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSREFLOG) && !defined(MULIB_VCSREFLOG_IMPLEMENTED)
#define MULIB_VCSREFLOG_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsreflog_parse(const void *data,size_t n,mulib_vcsreflog_entry *out){
    const char *p=data,*a,*b,*tab;mulib_vcsreflog_entry e;
    if(!p||!out||!(a=memchr(p,' ',n))||!(b=memchr(a+1,' ',n-(size_t)(a+1-p)))||!(tab=memchr(b+1,'\t',n-(size_t)(b+1-p)))||!mulib_vcsoid_parse(p,(size_t)(a-p),&e.old_id)||!mulib_vcsoid_parse(a+1,(size_t)(b-a-1),&e.new_id)||e.old_id.length!=e.new_id.length)return 0;
    if(n&&p[n-1]=='\n')n--;
    if(memchr(p,'\n',n)||memchr(p,0,n))return 0;
    e.identity=b+1;e.identity_length=(size_t)(tab-b-1);e.message=tab+1;e.message_length=n-(size_t)(tab+1-p);*out=e;return 1;
}
int mulib_vcsreflog_encode(const mulib_vcsreflog_entry *e,mulib_buffer_t *out){
    char a[65],b[65];mulib_buffer_t tmp={0};
    if(!e||!out||!mulib_vcsoid_format(&e->old_id,a)||!mulib_vcsoid_format(&e->new_id,b)||e->old_id.length!=e->new_id.length||!e->identity||!e->identity_length||memchr(e->identity,'\n',e->identity_length)||memchr(e->identity,'\t',e->identity_length)||memchr(e->identity,0,e->identity_length)||(!e->message&&e->message_length)||(e->message_length&&(memchr(e->message,'\n',e->message_length)||memchr(e->message,0,e->message_length))))return 0;
    return mv_finish(out,&tmp,mv_append(&tmp,a)&&mv_byte(&tmp,' ')&&mv_append(&tmp,b)&&mv_byte(&tmp,' ')&&mulib_buffer_append(&tmp,e->identity,e->identity_length)&&mv_byte(&tmp,'\t')&&mulib_buffer_append(&tmp,e->message,e->message_length)&&mv_byte(&tmp,'\n'));
}
#endif
