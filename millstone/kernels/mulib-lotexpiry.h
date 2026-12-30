/* Calculate days to expiry from signed day ordinals, with overflow checking.
 * Define MULIB_IMPL_LOTEXPIRY in exactly one C translation unit.
 * See manual/mulib-lotexpiry.md for scope and ownership.
 */
#ifndef MULIB_LOTEXPIRY_H
#define MULIB_LOTEXPIRY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_lotexpiry_days(int64_t expiry,int64_t today,int64_t *days);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_LOTEXPIRY) && !defined(MULIB_LOTEXPIRY_IMPLEMENTED)
#define MULIB_LOTEXPIRY_IMPLEMENTED
int mulib_lotexpiry_days(int64_t expiry,int64_t today,int64_t *days){
    if(!days||(today>0&&expiry<INT64_MIN+today)||(today<0&&expiry>INT64_MAX+today))return 0;
    *days=expiry-today;
    return 1;
}
#endif
