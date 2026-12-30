/* Exact rational conversion for nonnegative integral units.
 * Define MULIB_IMPL_UNITCONVERT in exactly one C translation unit.
 * See manual/mulib-unitconvert.md for scope and ownership.
 */
#ifndef MULIB_UNITCONVERT_H
#define MULIB_UNITCONVERT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_unitconvert_exact(uint32_t count,uint32_t num,uint32_t den,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_UNITCONVERT) && !defined(MULIB_UNITCONVERT_IMPLEMENTED)
#define MULIB_UNITCONVERT_IMPLEMENTED
int mulib_unitconvert_exact(uint32_t count,uint32_t num,uint32_t den,uint32_t *out) {
    if(!out||!num||!den)return 0;
    uint64_t x=(uint64_t)count*num;
    if(x%den||x/den>UINT32_MAX)return 0;
    *out=(uint32_t)(x/den);
    return 1;
}
#endif
