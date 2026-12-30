/* Append sequence-numbered bounded byte records through a caller supplied durable append callback.
 * Define MULIB_IMPL_EVENTLOG in exactly one C translation unit.
 * See manual/mulib-eventlog.md for scope and ownership.
 */
#ifndef MULIB_EVENTLOG_H
#define MULIB_EVENTLOG_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_eventlog_append_fn)(void *,uint64_t,const uint8_t *,size_t);
typedef struct {uint64_t last;void *ctx;mulib_eventlog_append_fn append;} mulib_eventlog_log;
int mulib_eventlog_write(mulib_eventlog_log *l,const uint8_t *bytes,size_t n,uint64_t *seq);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EVENTLOG) && !defined(MULIB_EVENTLOG_IMPLEMENTED)
#define MULIB_EVENTLOG_IMPLEMENTED
int mulib_eventlog_write(mulib_eventlog_log *l,const uint8_t *bytes,size_t n,uint64_t *seq){
    if(!l||!bytes||!n||!seq||!l->append||l->last==UINT64_MAX)return 0;
    uint64_t s=l->last+1;
    if(!l->append(l->ctx,s,bytes,n))return 0;
    l->last=s;
    *seq=s;
    return 1;
}
#endif
