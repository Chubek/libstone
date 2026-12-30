/* Compute an immediate ceiling effective priority for active held resources.
 * Define MULIB_IMPL_PRIORITYCEILING in exactly one C translation unit.
 * See manual/mulib-priorityceiling.md for scope and ownership.
 */
#ifndef MULIB_PRIORITYCEILING_H
#define MULIB_PRIORITYCEILING_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t mulib_priorityceiling_effective(uint32_t base,const uint32_t *ceilings,const uint8_t *held,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PRIORITYCEILING) && !defined(MULIB_PRIORITYCEILING_IMPLEMENTED)
#define MULIB_PRIORITYCEILING_IMPLEMENTED
uint32_t mulib_priorityceiling_effective(uint32_t base,const uint32_t *ceilings,const uint8_t *held,size_t n){
    for(size_t i=0;i<n;i++)if(held[i]&&ceilings[i]<base)base=ceilings[i];
    return base;
}
#endif
