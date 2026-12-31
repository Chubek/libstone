/* Rate-monotonic selection of ready tasks with stable IDs.
 * Define MULIB_IMPL_RATEMONO in exactly one C translation unit.
 * See manual/mulib-ratemono.md for scope and ownership.
 */
#ifndef MULIB_RATEMONO_H
#define MULIB_RATEMONO_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,period,remaining;int ready;} mulib_ratemono_task;
int mulib_ratemono_choose(const mulib_ratemono_task *t,size_t n,size_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RATEMONO) && !defined(MULIB_RATEMONO_IMPLEMENTED)
#define MULIB_RATEMONO_IMPLEMENTED
int mulib_ratemono_choose(const mulib_ratemono_task *t,size_t n,size_t *out){
    if(!t||!out)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(t[i].ready&&t[i].period&&t[i].remaining&&(k==n||t[i].period<t[k].period||(t[i].period==t[k].period&&t[i].id<t[k].id)))k=i;
    if(k==n)return 0;
    *out=k;
    return 1;
}
#endif
