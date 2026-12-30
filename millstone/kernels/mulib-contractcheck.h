/* Evaluate ordered host invariant callbacks and return the first failing index.
 * Define MULIB_IMPL_CONTRACTCHECK in exactly one C translation unit.
 * See manual/mulib-contractcheck.md for scope and ownership.
 */
#ifndef MULIB_CONTRACTCHECK_H
#define MULIB_CONTRACTCHECK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_contractcheck_predicate)(const void *);
int mulib_contractcheck_run(const mulib_contractcheck_predicate *p,size_t n,const void *state,size_t *failure);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CONTRACTCHECK) && !defined(MULIB_CONTRACTCHECK_IMPLEMENTED)
#define MULIB_CONTRACTCHECK_IMPLEMENTED
int mulib_contractcheck_run(const mulib_contractcheck_predicate *p,size_t n,const void *state,size_t *failure){
    if(!p||!failure)return 0;
    for(size_t i=0;i<n;i++)if(!p[i]||!p[i](state)){
        *failure=i;
        return 0;
    }
    *failure=n;
    return 1;
}
#endif
