/* In-memory optimistic stream revision tracking.
 * Define MULIB_IMPL_EVENTSTORE in exactly one C translation unit.
 * See manual/mulib-eventstore.md for scope and ownership.
 */
#ifndef MULIB_EVENTSTORE_H
#define MULIB_EVENTSTORE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t stream,revision;} mulib_eventstore_version;
int mulib_eventstore_advance(mulib_eventstore_version *v,uint64_t expected,uint64_t count);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EVENTSTORE) && !defined(MULIB_EVENTSTORE_IMPLEMENTED)
#define MULIB_EVENTSTORE_IMPLEMENTED
int mulib_eventstore_advance(mulib_eventstore_version *v,uint64_t expected,uint64_t count){
    if(!v||!v->stream||v->revision!=expected||!count||count>UINT64_MAX-v->revision)return 0;
    v->revision+=count;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_EVENTSTORE_EXT_H
#define MULIB_EVENTSTORE_EXT_H
#include "detail/mulib-intellimart-core.h"
typedef int (*mulib_eventstore_append_fn)(void *,uint64_t stream,uint64_t expected,const uint64_t *events,size_t n);
/* Host callback must perform durable atomic CAS append. */
static inline int mulib_eventstore_append(mulib_eventstore_version *v,uint64_t expected,const uint64_t *events,size_t n,mulib_eventstore_append_fn fn,void *ctx) {
    if(!v||!events||!n||!fn)return 0;
    mulib_eventstore_version next=*v;
    if(!mulib_eventstore_advance(&next,expected,n)||!fn(ctx,v->stream,expected,events,n))return 0;
    *v=next;return 1;
}
#endif /* MULIB_EVENTSTORE_EXT_H */
