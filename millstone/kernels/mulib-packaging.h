/* Convert complete packages to base units and back with a remainder.
 * Define MULIB_IMPL_PACKAGING in exactly one C translation unit.
 * See manual/mulib-packaging.md for scope and ownership.
 */
#ifndef MULIB_PACKAGING_H
#define MULIB_PACKAGING_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_packaging_expand(uint64_t packs,uint64_t units,uint64_t *out);
int mulib_packaging_split(uint64_t base,uint64_t units,uint64_t *packs,uint64_t *remainder);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PACKAGING) && !defined(MULIB_PACKAGING_IMPLEMENTED)
#define MULIB_PACKAGING_IMPLEMENTED
int mulib_packaging_expand(uint64_t packs,uint64_t units,uint64_t *out) {
    if(!out||!units||packs>UINT64_MAX/units)return 0;
    *out=packs*units;
    return 1;
}
int mulib_packaging_split(uint64_t base,uint64_t units,uint64_t *packs,uint64_t *remainder){
    if(!units||!packs||!remainder)return 0;
    *packs=base/units;
    *remainder=base%units;
    return 1;
}
#endif
