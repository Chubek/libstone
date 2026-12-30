/* Fixed-priority selection of ready tasks with stable IDs.
 * Define MULIB_IMPL_RTSCHED in exactly one C translation unit.
 * See manual/mulib-rtsched.md for scope and ownership.
 */
#ifndef MULIB_RTSCHED_H
#define MULIB_RTSCHED_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,priority,remaining;int ready;} mulib_rtsched_task;
int mulib_rtsched_choose(const mulib_rtsched_task *t,size_t n,size_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RTSCHED) && !defined(MULIB_RTSCHED_IMPLEMENTED)
#define MULIB_RTSCHED_IMPLEMENTED
int mulib_rtsched_choose(const mulib_rtsched_task *t,size_t n,size_t *out){
    if(!t||!out)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(t[i].ready&&t[i].remaining&&(k==n||t[i].priority<t[k].priority||(t[i].priority==t[k].priority&&t[i].id<t[k].id)))k=i;
    if(k==n)return 0;
    *out=k;
    return 1;
}
#endif
