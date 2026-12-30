/* Aggregate matching-lot custody quantities and unconfirmed locations.
 * Define MULIB_IMPL_RECALL in exactly one C translation unit.
 * See manual/mulib-recall.md for scope and ownership.
 */
#ifndef MULIB_RECALL_H
#define MULIB_RECALL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t lot,quantity;int confirmed;} mulib_recall_custody;
int mulib_recall_totals(const mulib_recall_custody *c,size_t n,uint64_t lot,uint64_t *confirmed,uint64_t *unknown);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RECALL) && !defined(MULIB_RECALL_IMPLEMENTED)
#define MULIB_RECALL_IMPLEMENTED
int mulib_recall_totals(const mulib_recall_custody *c,size_t n,uint64_t lot,uint64_t *confirmed,uint64_t *unknown) {
    if(!c||!confirmed||!unknown||!lot)return 0;
    uint64_t a=0,b=0;
    for(size_t i=0;i<n;i++)if(c[i].lot==lot){
        uint64_t *v=c[i].confirmed?&a:&b;
        if(c[i].quantity>UINT64_MAX-*v)return 0;
        *v+=c[i].quantity;
    }
    *confirmed=a;
    *unknown=b;
    return 1;
}
#endif
