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
