/* M/M/1 steady-state utilization and mean waiting times.
 * Define MULIB_IMPL_QUEUING in exactly one C translation unit.
 * See manual/mulib-queuing.md for scope and ownership.
 */
#ifndef MULIB_QUEUING_H
#define MULIB_QUEUING_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {double utilization,system,queue;} mulib_queuing_result;
int mulib_queuing_mm1(double arrival,double service,mulib_queuing_result *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_QUEUING) && !defined(MULIB_QUEUING_IMPLEMENTED)
#define MULIB_QUEUING_IMPLEMENTED
int mulib_queuing_mm1(double arrival,double service,mulib_queuing_result *out){
    if(!out||!isfinite(arrival)||!isfinite(service)||arrival<0||service<=arrival)return 0;
    double r=arrival/service,w=1/(service-arrival);
    if(!isfinite(w))return 0;
    *out=(mulib_queuing_result){
    r,w,r*w}
    ;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_QUEUING_EXT_H
#define MULIB_QUEUING_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Erlang-C M/M/c via stable Erlang-B recurrence (times, not queue lengths). */
static inline int mulib_queuing_mmc(double arrival,double service,uint32_t servers,mulib_queuing_result *out) {
    if(!out||!servers||!isfinite(arrival)||!isfinite(service)||arrival<0||service<=0)return 0;
    double a=arrival/service,r=a/servers,b=1;
    if(!isfinite(a)||r>=1)return 0;
    for(uint32_t i=0;i<servers;i++){double x=a*b;b=x/((double)i+1+x);}
    double c=b/(1-r+r*b),w=c/(service*((double)servers-a)),system=w+1/service;
    if(!isfinite(w)||!isfinite(system))return 0;
    out->utilization=r;out->system=system;out->queue=w;return 1;
}
#endif /* MULIB_QUEUING_EXT_H */
