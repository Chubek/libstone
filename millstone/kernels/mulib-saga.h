/* Forward and reverse traversal of a linear compensating workflow.
 * Define MULIB_IMPL_SAGA in exactly one C translation unit.
 * See manual/mulib-saga.md for scope and ownership.
 */
#ifndef MULIB_SAGA_H
#define MULIB_SAGA_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {size_t steps,completed;int reversing;} mulib_saga_state;
int mulib_saga_next(const mulib_saga_state *s,size_t *step,int *undo);
int mulib_saga_complete(mulib_saga_state *s,size_t step,int success);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SAGA) && !defined(MULIB_SAGA_IMPLEMENTED)
#define MULIB_SAGA_IMPLEMENTED
int mulib_saga_next(const mulib_saga_state *s,size_t *step,int *undo){
    if(!s||!step||!undo||s->completed>s->steps)return 0;
    if(s->reversing){
        if(!s->completed)return 0;
        *step=s->completed-1;
        *undo=1;
    }
    else{
        if(s->completed==s->steps)return 0;
        *step=s->completed;
        *undo=0;
    }
    return 1;
}
int mulib_saga_complete(mulib_saga_state *s,size_t step,int success){
    size_t i;
    int u;
    if(!mulib_saga_next(s,&i,&u)||i!=step)return 0;
    if(!success){
        if(u)return 0;
        s->reversing=1;
    }
    else if(u)s->completed--;
    else s->completed++;
    return 1;
}
#endif
