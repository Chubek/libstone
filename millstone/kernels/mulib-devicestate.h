/* Device lifecycle state with boot generation and freshness checks.
 * Define MULIB_IMPL_DEVICESTATE in exactly one C translation unit.
 * See manual/mulib-devicestate.md for scope and ownership.
 */
#ifndef MULIB_DEVICESTATE_H
#define MULIB_DEVICESTATE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t generation,seq,last;int online;} mulib_devicestate_state;
int mulib_devicestate_boot(mulib_devicestate_state *s,uint64_t generation,uint64_t now);
int mulib_devicestate_observe(mulib_devicestate_state *s,uint64_t generation,uint64_t seq,uint64_t now);
int mulib_devicestate_fresh(const mulib_devicestate_state *s,uint64_t now,uint64_t max_age);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DEVICESTATE) && !defined(MULIB_DEVICESTATE_IMPLEMENTED)
#define MULIB_DEVICESTATE_IMPLEMENTED
int mulib_devicestate_boot(mulib_devicestate_state *s,uint64_t generation,uint64_t now){
    if(!s||generation<=s->generation)return 0;
    *s=(mulib_devicestate_state){
    generation,0,now,1}
    ;
    return 1;
}
int mulib_devicestate_observe(mulib_devicestate_state *s,uint64_t generation,uint64_t seq,uint64_t now){
    if(!s||!s->online||generation!=s->generation||seq<=s->seq||now<s->last)return 0;
    s->seq=seq;
    s->last=now;
    return 1;
}
int mulib_devicestate_fresh(const mulib_devicestate_state *s,uint64_t now,uint64_t max_age){
    return s&&s->online&&s->seq&&now>=s->last&&now-s->last<=max_age;
}
#endif
