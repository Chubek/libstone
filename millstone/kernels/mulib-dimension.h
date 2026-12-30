/* Seven-base SI dimension exponent algebra.
 * Define MULIB_IMPL_DIMENSION in exactly one C translation unit.
 * See manual/mulib-dimension.md for scope and ownership.
 */
#ifndef MULIB_DIMENSION_H
#define MULIB_DIMENSION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {int8_t e[7];} mulib_dimension_value;
int mulib_dimension_combine(mulib_dimension_value a,mulib_dimension_value b,int divide,mulib_dimension_value *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DIMENSION) && !defined(MULIB_DIMENSION_IMPLEMENTED)
#define MULIB_DIMENSION_IMPLEMENTED
int mulib_dimension_combine(mulib_dimension_value a,mulib_dimension_value b,int divide,mulib_dimension_value *out) {
    mulib_dimension_value v;
    if(!out)return 0;
    for(size_t i=0;i<7;i++){
        int x=a.e[i]+(divide?-b.e[i]:b.e[i]);
        if(x<INT8_MIN||x>INT8_MAX)return 0;
        v.e[i]=(int8_t)x;
    }
    *out=v;
    return 1;
}
#endif
