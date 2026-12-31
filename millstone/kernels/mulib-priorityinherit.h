/* Propagate inherited priorities over a wait-for ownership graph.
 * Define MULIB_IMPL_PRIORITYINHERIT in exactly one C translation unit.
 * See manual/mulib-priorityinherit.md for scope and ownership.
 */
#ifndef MULIB_PRIORITYINHERIT_H
#define MULIB_PRIORITYINHERIT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_priorityinherit_compute(const uint32_t *base,const size_t *waits,size_t n,uint32_t *effective);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PRIORITYINHERIT) && !defined(MULIB_PRIORITYINHERIT_IMPLEMENTED)
#define MULIB_PRIORITYINHERIT_IMPLEMENTED
int mulib_priorityinherit_compute(const uint32_t *base,const size_t *waits,size_t n,uint32_t *effective){
    if(!base||!waits||!effective)return 0;
    for(size_t i=0;i<n;i++)if(waits[i]!=SIZE_MAX&&waits[i]>=n)return 0;
    for(size_t i=0;i<n;i++)effective[i]=base[i];
    int change;
    do{
        change=0;
        for(size_t i=0;i<n;i++)if(waits[i]!=SIZE_MAX&&effective[i]<effective[waits[i]]){
            effective[waits[i]]=effective[i];
            change=1;
        }
    }
    while(change);
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_PRIORITYINHERIT_EXT_H
#define MULIB_PRIORITYINHERIT_EXT_H
#include "detail/mulib-intellimart-core.h"
/* 1 acyclic, 2 cycle, 0 malformed. Each task waits on at most one owner. */
static inline int mulib_priorityinherit_deadlock(const size_t *waits,size_t n) {
    if(!waits)return 0;
    for(size_t i=0;i<n;i++)if(waits[i]!=SIZE_MAX&&waits[i]>=n)return 0;
    for(size_t i=0;i<n;i++){
        size_t slow=i,fast=i;
        for(;;){
            slow=waits[slow];fast=waits[fast];if(slow==SIZE_MAX||fast==SIZE_MAX)break;
            fast=waits[fast];if(fast==SIZE_MAX)break;
            if(slow==fast)return 2;
        }
    }
    return 1;
}
#endif /* MULIB_PRIORITYINHERIT_EXT_H */
