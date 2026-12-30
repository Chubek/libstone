/* Choose earliest unexpired available lot with stable identifier tie-break.
 * Define MULIB_IMPL_FEFO in exactly one C translation unit.
 * See manual/mulib-fefo.md for scope and ownership.
 */
#ifndef MULIB_FEFO_H
#define MULIB_FEFO_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t lot,available;int64_t expiry;} mulib_fefo_lot;
int mulib_fefo_select(const mulib_fefo_lot *l,size_t n,int64_t now,size_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_FEFO) && !defined(MULIB_FEFO_IMPLEMENTED)
#define MULIB_FEFO_IMPLEMENTED
int mulib_fefo_select(const mulib_fefo_lot *l,size_t n,int64_t now,size_t *out) {
    if(!l||!out)return 0;
    size_t k=n;
    for(size_t i=0;i<n;i++)if(l[i].available&&l[i].lot&&l[i].expiry>now&&(k==n||l[i].expiry<l[k].expiry||(l[i].expiry==l[k].expiry&&l[i].lot<l[k].lot)))k=i;
    if(k==n)return 0;
    *out=k;
    return 1;
}
#endif
