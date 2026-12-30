/* Estimate unit and fractional stock shortfall.
 * Define MULIB_IMPL_SHRINKAGE in exactly one C translation unit.
 * See manual/mulib-shrinkage.md for scope and ownership.
 */
#ifndef MULIB_SHRINKAGE_H
#define MULIB_SHRINKAGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_shrinkage_measure(uint64_t expected,uint64_t actual,uint64_t *missing,double *rate);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SHRINKAGE) && !defined(MULIB_SHRINKAGE_IMPLEMENTED)
#define MULIB_SHRINKAGE_IMPLEMENTED
int mulib_shrinkage_measure(uint64_t expected,uint64_t actual,uint64_t *missing,double *rate){
    if(!missing||!rate)return 0;
    *missing=expected>actual?expected-actual:0;
    *rate=expected?(double)*missing/(double)expected:0;
    return 1;
}
#endif
