/* Derive available stock from physical, reserved and quarantine amounts.
 * Define MULIB_IMPL_STOCKBALANCE in exactly one C translation unit.
 * See manual/mulib-stockbalance.md for scope and ownership.
 */
#ifndef MULIB_STOCKBALANCE_H
#define MULIB_STOCKBALANCE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_stockbalance_available(uint64_t physical,uint64_t reserved,uint64_t quarantine,uint64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STOCKBALANCE) && !defined(MULIB_STOCKBALANCE_IMPLEMENTED)
#define MULIB_STOCKBALANCE_IMPLEMENTED
int mulib_stockbalance_available(uint64_t physical,uint64_t reserved,uint64_t quarantine,uint64_t *out) {
    if(!out||reserved>physical||quarantine>physical-reserved)return 0;
    *out=physical-reserved-quarantine;
    return 1;
}
#endif
