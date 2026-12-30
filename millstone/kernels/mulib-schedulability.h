/* Fixed-priority response-time analysis for independent periodic constrained-deadline tasks.
 * Define MULIB_IMPL_SCHEDULABILITY in exactly one C translation unit.
 * See manual/mulib-schedulability.md for scope and ownership.
 */
#ifndef MULIB_SCHEDULABILITY_H
#define MULIB_SCHEDULABILITY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t execution,period,deadline;} mulib_schedulability_task;
int mulib_schedulability_check(const mulib_schedulability_task *t,size_t n,uint64_t blocking,size_t budget,uint64_t *response);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SCHEDULABILITY) && !defined(MULIB_SCHEDULABILITY_IMPLEMENTED)
#define MULIB_SCHEDULABILITY_IMPLEMENTED
int mulib_schedulability_check(const mulib_schedulability_task *t,size_t n,uint64_t blocking,size_t budget,uint64_t *response){
    if(!t||!response||!budget)return 0;
    for(size_t i=0;i<n;i++)if(!t[i].period||!t[i].deadline||t[i].deadline>t[i].period||!t[i].execution)return 0;
    for(size_t i=0;i<n;i++){
        if(blocking>UINT64_MAX-t[i].execution)return 0;
        uint64_t base=blocking+t[i].execution,r=base;
        size_t k=0;
        for(;;){
            if(r>t[i].deadline)return 2;
            if(k++==budget)return 3;
            uint64_t x=base;
            for(size_t j=0;j<i;j++){
                uint64_t jobs=r/t[j].period+(r%t[j].period!=0);
                if(jobs>(UINT64_MAX-x)/t[j].execution)return 0;
                x+=jobs*t[j].execution;
            }
            if(x==r)break;
            r=x;
        }
        response[i]=r;
    }
    return 1;
}
#endif
