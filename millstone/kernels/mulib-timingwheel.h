/* Bounded single-level timer bucket with absolute deadline scan.
 * Define MULIB_IMPL_TIMINGWHEEL in exactly one C translation unit.
 * See manual/mulib-timingwheel.md for scope and ownership.
 */
#ifndef MULIB_TIMINGWHEEL_H
#define MULIB_TIMINGWHEEL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,deadline;int active;} mulib_timingwheel_timer;
int mulib_timingwheel_insert(mulib_timingwheel_timer *t,size_t n,uint64_t id,uint64_t deadline);
int mulib_timingwheel_pop(mulib_timingwheel_timer *t,size_t n,uint64_t now,uint64_t *id);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TIMINGWHEEL) && !defined(MULIB_TIMINGWHEEL_IMPLEMENTED)
#define MULIB_TIMINGWHEEL_IMPLEMENTED
int mulib_timingwheel_insert(mulib_timingwheel_timer *t,size_t n,uint64_t id,uint64_t deadline){
    if(!t||!id)return 0;
    size_t free_slot=n;
    for(size_t i=0;i<n;i++){
        if(t[i].active&&t[i].id==id)return 0;
        if(!t[i].active&&free_slot==n)free_slot=i;
    }
    if(free_slot==n)return 0;
    t[free_slot]=(mulib_timingwheel_timer){
    id,deadline,1}
    ;
    return 1;
}
int mulib_timingwheel_pop(mulib_timingwheel_timer *t,size_t n,uint64_t now,uint64_t *id){
    if(!t||!id)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(t[i].active&&t[i].deadline<=now&&(k==n||t[i].deadline<t[k].deadline||(t[i].deadline==t[k].deadline&&t[i].id<t[k].id)))k=i;
    if(k==n)return 0;
    *id=t[k].id;
    t[k].active=0;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_TIMINGWHEEL_EXT_H
#define MULIB_TIMINGWHEEL_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Bounded binary min-heap alternative to the legacy scanning timer table. */
typedef struct {mulib_timingwheel_timer *items;size_t count,capacity;} mulib_timingwheel_heap;
static inline int mulib_timingwheel_before(mulib_timingwheel_timer a,mulib_timingwheel_timer b) {
    return a.deadline<b.deadline||(a.deadline==b.deadline&&a.id<b.id);
}
static inline void mulib_timingwheel_sift(mulib_timingwheel_heap *h,size_t i) {
    while(i&&mulib_timingwheel_before(h->items[i],h->items[(i-1)/2])){
        size_t p=(i-1)/2;mulib_timingwheel_timer x=h->items[p];h->items[p]=h->items[i];h->items[i]=x;i=p;
    }
    while(i<h->count/2){
        size_t j=i*2+1;
        if(j+1<h->count&&mulib_timingwheel_before(h->items[j+1],h->items[j]))j++;
        if(!mulib_timingwheel_before(h->items[j],h->items[i]))break;
        mulib_timingwheel_timer x=h->items[j];h->items[j]=h->items[i];h->items[i]=x;i=j;
    }
}
static inline int mulib_timingwheel_heap_insert(mulib_timingwheel_heap *h,uint64_t id,uint64_t deadline) {
    if(!h||!h->items||h->count>=h->capacity||!id)return 0;
    for(size_t i=0;i<h->count;i++)if(h->items[i].id==id)return 0;
    size_t i=h->count++;h->items[i].id=id;h->items[i].deadline=deadline;h->items[i].active=1;mulib_timingwheel_sift(h,i);return 1;
}
static inline int mulib_timingwheel_heap_cancel(mulib_timingwheel_heap *h,uint64_t id) {
    if(!h||!h->items||h->count>h->capacity||!id)return 0;
    size_t i=0;while(i<h->count&&h->items[i].id!=id)i++;
    if(i==h->count)return 0;
    h->count--;if(i<h->count){h->items[i]=h->items[h->count];mulib_timingwheel_sift(h,i);}return 1;
}
static inline int mulib_timingwheel_heap_pop(mulib_timingwheel_heap *h,uint64_t now,uint64_t *id) {
    if(!h||!h->items||!id||!h->count||h->count>h->capacity||h->items[0].deadline>now)return 0;
    *id=h->items[0].id;return mulib_timingwheel_heap_cancel(h,*id);
}
#endif /* MULIB_TIMINGWHEEL_EXT_H */
