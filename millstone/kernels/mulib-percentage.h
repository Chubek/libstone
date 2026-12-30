/* Checked basis-point calculation with floor rounding.
 * Define MULIB_IMPL_PERCENTAGE in exactly one C translation unit.
 * See manual/mulib-percentage.md for scope and ownership.
 */
#ifndef MULIB_PERCENTAGE_H
#define MULIB_PERCENTAGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_percentage_floor(uint32_t amount,uint32_t basis_points,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PERCENTAGE) && !defined(MULIB_PERCENTAGE_IMPLEMENTED)
#define MULIB_PERCENTAGE_IMPLEMENTED
int mulib_percentage_floor(uint32_t amount,uint32_t basis_points,uint32_t *out) {
    if(!out||basis_points>10000)return 0;
    *out=(uint32_t)((uint64_t)amount*basis_points/10000);
    return 1;
}
#endif
