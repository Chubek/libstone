/* Merge fixed-membership positive/negative counters.
 * Define MULIB_IMPL_CRDT_COUNTER in exactly one C translation unit.
 * See manual/mulib-crdt-counter.md for scope and ownership.
 */
#ifndef MULIB_CRDT_COUNTER_H
#define MULIB_CRDT_COUNTER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t p,n;} mulib_crdt_counter_component;
int mulib_crdt_counter_add(mulib_crdt_counter_component *a,size_t n,size_t member,int64_t delta);
void mulib_crdt_counter_merge(mulib_crdt_counter_component *a,const mulib_crdt_counter_component *b,size_t n);
int mulib_crdt_counter_value(const mulib_crdt_counter_component *a,size_t n,int64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CRDT_COUNTER) && !defined(MULIB_CRDT_COUNTER_IMPLEMENTED)
#define MULIB_CRDT_COUNTER_IMPLEMENTED
int mulib_crdt_counter_add(mulib_crdt_counter_component *a,size_t n,size_t member,int64_t delta){
    if(!a||member>=n)return 0;
    uint64_t v=delta<0?(uint64_t)(-(delta+1))+1:(uint64_t)delta;
    uint64_t *p=delta<0?&a[member].n:&a[member].p;
    if(v>UINT64_MAX-*p)return 0;
    *p+=v;
    return 1;
}
void mulib_crdt_counter_merge(mulib_crdt_counter_component *a,const mulib_crdt_counter_component *b,size_t n){
    if(!a||!b)return;
    for(size_t i=0;i<n;i++){
        if(b[i].p>a[i].p)a[i].p=b[i].p;
        if(b[i].n>a[i].n)a[i].n=b[i].n;
    }
}
int mulib_crdt_counter_value(const mulib_crdt_counter_component *a,size_t n,int64_t *out){
    if(!a||!out)return 0;
    uint64_t p=0,m=0;
    for(size_t i=0;i<n;i++){
        if(a[i].p>UINT64_MAX-p||a[i].n>UINT64_MAX-m)return 0;
        p+=a[i].p;
        m+=a[i].n;
    }
    uint64_t d=p>=m?p-m:m-p;
    if(m>p&&d==UINT64_C(1)+INT64_MAX){*out=INT64_MIN;return 1;}
    if(d>INT64_MAX)return 0;
    *out=p>=m?(int64_t)d:-(int64_t)d;
    return 1;
}
#endif
