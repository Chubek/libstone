/* Evaluate arrivals, waiting and service in a fixed route with time windows.
 * Define MULIB_IMPL_VRPTW in exactly one C translation unit.
 * See manual/mulib-vrptw.md for scope and ownership.
 */
#ifndef MULIB_VRPTW_H
#define MULIB_VRPTW_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t earliest,latest,service,travel;} mulib_vrptw_stop;
int mulib_vrptw_schedule(const mulib_vrptw_stop *s,size_t n,uint64_t start,uint64_t *arrival,uint64_t *finish);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VRPTW) && !defined(MULIB_VRPTW_IMPLEMENTED)
#define MULIB_VRPTW_IMPLEMENTED
int mulib_vrptw_schedule(const mulib_vrptw_stop *s,size_t n,uint64_t start,uint64_t *arrival,uint64_t *finish){
    if(!s||!arrival||!finish)return 0;
    uint64_t t=start;
    for(size_t i=0;i<n;i++){
        if(s[i].travel>UINT64_MAX-t)return 0;
        t+=s[i].travel;
        if(t<s[i].earliest)t=s[i].earliest;
        if(t>s[i].latest||s[i].service>UINT64_MAX-t)return 0;
        arrival[i]=t;
        t+=s[i].service;
    }
    *finish=t;
    return 1;
}
#endif
