/* Checked fixed-scale decimal addition and multiplication.
 * Define MULIB_IMPL_DECIMAL in exactly one C translation unit.
 * See manual/mulib-decimal.md for scope and ownership.
 */
#ifndef MULIB_DECIMAL_H
#define MULIB_DECIMAL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {int64_t coefficient; uint8_t scale;} mulib_decimal_value;
int mulib_decimal_add(mulib_decimal_value a,mulib_decimal_value b,mulib_decimal_value *out);
int mulib_decimal_mul(mulib_decimal_value a,mulib_decimal_value b,mulib_decimal_value *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DECIMAL) && !defined(MULIB_DECIMAL_IMPLEMENTED)
#define MULIB_DECIMAL_IMPLEMENTED
int mulib_decimal_add(mulib_decimal_value a,mulib_decimal_value b,mulib_decimal_value *out) {
    if(!out||a.scale!=b.scale||a.scale>18)return 0;
    if((b.coefficient>0&&a.coefficient>INT64_MAX-b.coefficient)||(b.coefficient<0&&a.coefficient<INT64_MIN-b.coefficient))return 0;
    *out=(mulib_decimal_value){
    a.coefficient+b.coefficient,a.scale}
    ;
    return 1;
}
int mulib_decimal_mul(mulib_decimal_value a,mulib_decimal_value b,mulib_decimal_value *out) {
    int64_t x=a.coefficient,y=b.coefficient;
    if(!out||a.scale>18||b.scale>18||a.scale+b.scale>18)return 0;
    if(x>0?(y>0?x>INT64_MAX/y:y<INT64_MIN/x):x<0?(y>0?x<INT64_MIN/y:y<0&&x<INT64_MAX/y):0)return 0;
    *out=(mulib_decimal_value){
    x*y,(uint8_t)(a.scale+b.scale)}
    ;
    return 1;
}
#endif
