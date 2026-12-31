/* Calculate counted versus expected discrepancy without signed overflow.
 * Define MULIB_IMPL_STOCKCOUNT in exactly one C translation unit.
 * See manual/mulib-stockcount.md for scope and ownership.
 */
#ifndef MULIB_STOCKCOUNT_H
#define MULIB_STOCKCOUNT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_stockcount_delta(uint64_t expected,uint64_t counted,int64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STOCKCOUNT) && !defined(MULIB_STOCKCOUNT_IMPLEMENTED)
#define MULIB_STOCKCOUNT_IMPLEMENTED
int mulib_stockcount_delta(uint64_t expected,uint64_t counted,int64_t *out) {
    if(!out)return 0;
    uint64_t d=expected>counted?expected-counted:counted-expected;
    if(expected>counted&&d==UINT64_C(1)+INT64_MAX){*out=INT64_MIN;return 1;}
    if(d>INT64_MAX)return 0;
    *out=expected>counted?-(int64_t)d:(int64_t)d;
    return 1;
}
#endif
