/* Hybrid logical clock update with supplied physical time.
 * Define MULIB_IMPL_HYBRIDCLOCK in exactly one C translation unit.
 * See manual/mulib-hybridclock.md for scope and ownership.
 */
#ifndef MULIB_HYBRIDCLOCK_H
#define MULIB_HYBRIDCLOCK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t physical;uint32_t logical;} mulib_hybridclock_time;
int mulib_hybridclock_update(mulib_hybridclock_time *local,mulib_hybridclock_time remote,uint64_t wall);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_HYBRIDCLOCK) && !defined(MULIB_HYBRIDCLOCK_IMPLEMENTED)
#define MULIB_HYBRIDCLOCK_IMPLEMENTED
int mulib_hybridclock_update(mulib_hybridclock_time *local,mulib_hybridclock_time remote,uint64_t wall){
    if(!local)return 0;
    uint64_t p=local->physical>remote.physical?local->physical:remote.physical;
    if(wall>p){
        *local=(mulib_hybridclock_time){
        wall,0}
        ;
        return 1;
    }
    uint32_t l=0;
    if(p==local->physical)l=local->logical;
    if(p==remote.physical&&remote.logical>l)l=remote.logical;
    if(l==UINT32_MAX)return 0;
    *local=(mulib_hybridclock_time){
    p,l+1}
    ;
    return 1;
}
#endif
