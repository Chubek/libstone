/* Earliest-deadline-first selection of ready tasks with stable IDs.
 * Define MULIB_IMPL_EDF in exactly one C translation unit.
 * See manual/mulib-edf.md for scope and ownership.
 */
#ifndef MULIB_EDF_H
#define MULIB_EDF_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,deadline,remaining;int ready;} mulib_edf_task;
int mulib_edf_choose(const mulib_edf_task *t,size_t n,size_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EDF) && !defined(MULIB_EDF_IMPLEMENTED)
#define MULIB_EDF_IMPLEMENTED
int mulib_edf_choose(const mulib_edf_task *t,size_t n,size_t *out){
    if(!t||!out)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(t[i].ready&&t[i].remaining&&(k==n||t[i].deadline<t[k].deadline||(t[i].deadline==t[k].deadline&&t[i].id<t[k].id)))k=i;
    if(k==n)return 0;
    *out=k;
    return 1;
}
#endif
