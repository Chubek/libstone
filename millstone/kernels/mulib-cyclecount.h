/* Select next cycle-count location by earliest due date and identifier.
 * Define MULIB_IMPL_CYCLECOUNT in exactly one C translation unit.
 * See manual/mulib-cyclecount.md for scope and ownership.
 */
#ifndef MULIB_CYCLECOUNT_H
#define MULIB_CYCLECOUNT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,due;int enabled;} mulib_cyclecount_location;
int mulib_cyclecount_choose(const mulib_cyclecount_location *l,size_t n,uint64_t now,size_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CYCLECOUNT) && !defined(MULIB_CYCLECOUNT_IMPLEMENTED)
#define MULIB_CYCLECOUNT_IMPLEMENTED
int mulib_cyclecount_choose(const mulib_cyclecount_location *l,size_t n,uint64_t now,size_t *out){
    if(!l||!out)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(l[i].enabled&&l[i].due<=now&&(k==n||l[i].due<l[k].due||(l[i].due==l[k].due&&l[i].id<l[k].id)))k=i;
    if(k==n)return 0;
    *out=k;
    return 1;
}
#endif
