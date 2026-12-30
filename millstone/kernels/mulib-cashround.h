/* Round a nonnegative amount to nearest cash denomination, ties upward.
 * Define MULIB_IMPL_CASHROUND in exactly one C translation unit.
 * See manual/mulib-cashround.md for scope and ownership.
 */
#ifndef MULIB_CASHROUND_H
#define MULIB_CASHROUND_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_cashround_nearest(uint32_t amount,uint32_t step,uint32_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CASHROUND) && !defined(MULIB_CASHROUND_IMPLEMENTED)
#define MULIB_CASHROUND_IMPLEMENTED
int mulib_cashround_nearest(uint32_t amount,uint32_t step,uint32_t *out){
    if(!out||!step)return 0;
    uint32_t r=amount%step,q=amount-r;
    if(r>=step-r){
        if(q>UINT32_MAX-step)return 0;
        q+=step;
    }
    *out=q;
    return 1;
}
#endif
