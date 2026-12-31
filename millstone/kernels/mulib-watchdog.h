/* Monotonic liveness deadline accounting.
 * Define MULIB_IMPL_WATCHDOG in exactly one C translation unit.
 * See manual/mulib-watchdog.md for scope and ownership.
 */
#ifndef MULIB_WATCHDOG_H
#define MULIB_WATCHDOG_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t last,timeout;int armed;} mulib_watchdog_state;
int mulib_watchdog_kick(mulib_watchdog_state *s,uint64_t now);
int mulib_watchdog_expired(const mulib_watchdog_state *s,uint64_t now);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WATCHDOG) && !defined(MULIB_WATCHDOG_IMPLEMENTED)
#define MULIB_WATCHDOG_IMPLEMENTED
int mulib_watchdog_kick(mulib_watchdog_state *s,uint64_t now){
    if(!s||!s->timeout||(s->armed&&now<s->last))return 0;
    s->last=now;
    s->armed=1;
    return 1;
}
int mulib_watchdog_expired(const mulib_watchdog_state *s,uint64_t now){
    return s&&s->armed&&s->timeout&&now>=s->last&&now-s->last>=s->timeout;
}
#endif
