/* Remaining life in caller-supplied monotonic units and expiry classification.
 * Define MULIB_IMPL_SHELFLIFE in exactly one C translation unit.
 * See manual/mulib-shelflife.md for scope and ownership.
 */
#ifndef MULIB_SHELFLIFE_H
#define MULIB_SHELFLIFE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_shelflife_remaining(uint64_t expiry,uint64_t now,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SHELFLIFE) && !defined(MULIB_SHELFLIFE_IMPLEMENTED)
#define MULIB_SHELFLIFE_IMPLEMENTED
int mulib_shelflife_remaining(uint64_t expiry,uint64_t now,uint64_t *out){
    if(!out)return 0;
    *out=expiry>now?expiry-now:0;
    return expiry>now?1:2;
}
#endif
