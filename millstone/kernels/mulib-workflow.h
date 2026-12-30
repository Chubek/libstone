/* Deterministic state/event transition table with ambiguous transitions rejected.
 * Define MULIB_IMPL_WORKFLOW in exactly one C translation unit.
 * See manual/mulib-workflow.md for scope and ownership.
 */
#ifndef MULIB_WORKFLOW_H
#define MULIB_WORKFLOW_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t from,event,to;} mulib_workflow_rule;
int mulib_workflow_step(const mulib_workflow_rule *r,size_t n,uint32_t *state,uint32_t event);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WORKFLOW) && !defined(MULIB_WORKFLOW_IMPLEMENTED)
#define MULIB_WORKFLOW_IMPLEMENTED
int mulib_workflow_step(const mulib_workflow_rule *r,size_t n,uint32_t *state,uint32_t event){
    if(!r||!state)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(r[i].from==*state&&r[i].event==event){
        if(k!=n)return 0;
        k=i;
    }
    if(k==n)return 0;
    *state=r[k].to;
    return 1;
}
#endif
