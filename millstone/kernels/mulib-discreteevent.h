/* Stable bounded min-heap of events by timestamp and sequence.
 * Define MULIB_IMPL_DISCRETEEVENT in exactly one C translation unit.
 * See manual/mulib-discreteevent.md for scope and ownership.
 */
#ifndef MULIB_DISCRETEEVENT_H
#define MULIB_DISCRETEEVENT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t time,seq,payload;} mulib_discreteevent_event;
int mulib_discreteevent_before(mulib_discreteevent_event a,mulib_discreteevent_event b);
int mulib_discreteevent_push(mulib_discreteevent_event *h,size_t *n,size_t cap,mulib_discreteevent_event e);
int mulib_discreteevent_pop(mulib_discreteevent_event *h,size_t *n,mulib_discreteevent_event *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DISCRETEEVENT) && !defined(MULIB_DISCRETEEVENT_IMPLEMENTED)
#define MULIB_DISCRETEEVENT_IMPLEMENTED
int mulib_discreteevent_before(mulib_discreteevent_event a,mulib_discreteevent_event b){
    return a.time<b.time||(a.time==b.time&&a.seq<b.seq);
}
int mulib_discreteevent_push(mulib_discreteevent_event *h,size_t *n,size_t cap,mulib_discreteevent_event e){
    if(!h||!n||*n>=cap)return 0;
    size_t i=(*n)++;
    while(i){
        size_t p=(i-1)/2;
        if(!mulib_discreteevent_before(e,h[p]))break;
        h[i]=h[p];
        i=p;
    }
    h[i]=e;
    return 1;
}
int mulib_discreteevent_pop(mulib_discreteevent_event *h,size_t *n,mulib_discreteevent_event *out){
    if(!h||!n||!*n||!out)return 0;
    *out=h[0];
    mulib_discreteevent_event e=h[--*n];
    if(!*n)return 1;
    size_t i=0;
    while(i<*n/2){
        size_t j=2*i+1;
        if(j+1<*n&&mulib_discreteevent_before(h[j+1],h[j]))j++;
        if(!mulib_discreteevent_before(h[j],e))break;
        h[i]=h[j];
        i=j;
    }
    h[i]=e;
    return 1;
}
#endif
