/* Verify balanced debit and credit entries in one currency.
 * Define MULIB_IMPL_DOUBLEENTRY in exactly one C translation unit.
 * See manual/mulib-doubleentry.md for scope and ownership.
 */
#ifndef MULIB_DOUBLEENTRY_H
#define MULIB_DOUBLEENTRY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t account;uint32_t debit,credit;} mulib_doubleentry_entry;
int mulib_doubleentry_balanced(const mulib_doubleentry_entry *entries,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DOUBLEENTRY) && !defined(MULIB_DOUBLEENTRY_IMPLEMENTED)
#define MULIB_DOUBLEENTRY_IMPLEMENTED
int mulib_doubleentry_balanced(const mulib_doubleentry_entry *entries,size_t n) {
    if(!entries||n<2||n>UINT32_MAX)return 0;
    uint64_t d=0,c=0;
    for(size_t i=0;i<n;i++){
        if(!entries[i].account||(!entries[i].debit==!entries[i].credit))return 0;
        d+=entries[i].debit;
        c+=entries[i].credit;
    }
    return d==c;
}
#endif
