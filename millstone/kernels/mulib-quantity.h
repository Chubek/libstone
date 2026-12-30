/* Checked addition for integer quantities with unit identity.
 * Define MULIB_IMPL_QUANTITY in exactly one C translation unit.
 * See manual/mulib-quantity.md for scope and ownership.
 */
#ifndef MULIB_QUANTITY_H
#define MULIB_QUANTITY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {int64_t count;uint32_t unit;} mulib_quantity_value;
int mulib_quantity_add(mulib_quantity_value a,mulib_quantity_value b,mulib_quantity_value *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_QUANTITY) && !defined(MULIB_QUANTITY_IMPLEMENTED)
#define MULIB_QUANTITY_IMPLEMENTED
int mulib_quantity_add(mulib_quantity_value a,mulib_quantity_value b,mulib_quantity_value *out) {
    if(!out||!a.unit||a.unit!=b.unit||(b.count>0&&a.count>INT64_MAX-b.count)||(b.count<0&&a.count<INT64_MIN-b.count))return 0;
    *out=(mulib_quantity_value){
    a.count+b.count,a.unit}
    ;
    return 1;
}
#endif
