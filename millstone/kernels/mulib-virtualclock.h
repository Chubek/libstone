/* Advance deterministic virtual time with checked addition and monotonic seek.
 * Define MULIB_IMPL_VIRTUALCLOCK in exactly one C translation unit.
 * See manual/mulib-virtualclock.md for scope and ownership.
 */
#ifndef MULIB_VIRTUALCLOCK_H
#define MULIB_VIRTUALCLOCK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_virtualclock_advance(uint64_t *t,uint64_t delta);
int mulib_virtualclock_seek(uint64_t *t,uint64_t deadline);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VIRTUALCLOCK) && !defined(MULIB_VIRTUALCLOCK_IMPLEMENTED)
#define MULIB_VIRTUALCLOCK_IMPLEMENTED
int mulib_virtualclock_advance(uint64_t *t,uint64_t delta){
    if(!t||delta>UINT64_MAX-*t)return 0;
    *t+=delta;
    return 1;
}
int mulib_virtualclock_seek(uint64_t *t,uint64_t deadline){
    if(!t||deadline<*t)return 0;
    *t=deadline;
    return 1;
}
#endif
