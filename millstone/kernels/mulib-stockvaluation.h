/* Weighted average cost of current inventory and new receipt in minor units.
 * Define MULIB_IMPL_STOCKVALUATION in exactly one C translation unit.
 * See manual/mulib-stockvaluation.md for scope and ownership.
 */
#ifndef MULIB_STOCKVALUATION_H
#define MULIB_STOCKVALUATION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_stockvaluation_average(uint32_t stock,uint32_t cost,uint32_t added,uint32_t price,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STOCKVALUATION) && !defined(MULIB_STOCKVALUATION_IMPLEMENTED)
#define MULIB_STOCKVALUATION_IMPLEMENTED
int mulib_stockvaluation_average(uint32_t stock,uint32_t cost,uint32_t added,uint32_t price,uint32_t *out){
    if(!out||!(stock||added))return 0;
    uint64_t a=(uint64_t)stock*cost,b=(uint64_t)added*price;
    if(a>UINT64_MAX-b)return 0;
    *out=(uint32_t)((a+b)/((uint64_t)stock+added));
    return 1;
}
#endif
