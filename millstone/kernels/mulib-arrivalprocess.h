/* Deterministic exponential interarrival samples using xorshift64*.
 * Define MULIB_IMPL_ARRIVALPROCESS in exactly one C translation unit.
 * See manual/mulib-arrivalprocess.md for scope and ownership.
 */
#ifndef MULIB_ARRIVALPROCESS_H
#define MULIB_ARRIVALPROCESS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_arrivalprocess_next(uint64_t *seed,double rate,double *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ARRIVALPROCESS) && !defined(MULIB_ARRIVALPROCESS_IMPLEMENTED)
#define MULIB_ARRIVALPROCESS_IMPLEMENTED
int mulib_arrivalprocess_next(uint64_t *seed,double rate,double *out){
    if(!seed||!*seed||!out||!isfinite(rate)||rate<=0)return 0;
    uint64_t x=*seed;
    x^=x>>12;
    x^=x<<25;
    x^=x>>27;
    uint64_t r=x*UINT64_C(2685821657736338717);
    double u=((double)(r>>12)+0.5)/4503599627370496.0;
    double v=-log(u)/rate;
    if(!isfinite(v))return 0;
    *seed=x;
    *out=v;
    return 1;
}
#endif
