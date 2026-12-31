/* Online mean and sample variance of supplier lead-time observations.
 * Define MULIB_IMPL_SUPPLIERLEAD in exactly one C translation unit.
 * See manual/mulib-supplierlead.md for scope and ownership.
 */
#ifndef MULIB_SUPPLIERLEAD_H
#define MULIB_SUPPLIERLEAD_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t n;double mean,m2;} mulib_supplierlead_state;
int mulib_supplierlead_add(mulib_supplierlead_state *s,double v);
int mulib_supplierlead_variance(const mulib_supplierlead_state *s,double *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SUPPLIERLEAD) && !defined(MULIB_SUPPLIERLEAD_IMPLEMENTED)
#define MULIB_SUPPLIERLEAD_IMPLEMENTED
int mulib_supplierlead_add(mulib_supplierlead_state *s,double v){
    if(!s||!isfinite(v)||v<0||s->n==UINT64_MAX||(s->n&&(!isfinite(s->mean)||s->mean<0||!isfinite(s->m2)||s->m2<0)))return 0;
    mulib_supplierlead_state x=*s;
    if(!x.n){x.mean=0;x.m2=0;}
    x.n++;
    double d=v-x.mean;
    x.mean+=d/(double)x.n;
    x.m2+=d*(v-x.mean);
    if(!isfinite(x.mean)||!isfinite(x.m2))return 0;
    *s=x;
    return 1;
}
int mulib_supplierlead_variance(const mulib_supplierlead_state *s,double *out){
    if(!s||!out||s->n<2||!isfinite(s->m2)||s->m2<0)return 0;
    *out=s->m2/(double)(s->n-1);
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_SUPPLIERLEAD_EXT_H
#define MULIB_SUPPLIERLEAD_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_supplierlead_merge(mulib_supplierlead_state *a,const mulib_supplierlead_state *b) {
    if(!a||!b||(a->n&&(!isfinite(a->mean)||a->mean<0||!isfinite(a->m2)||a->m2<0))||(b->n&&(!isfinite(b->mean)||b->mean<0||!isfinite(b->m2)||b->m2<0))||b->n>UINT64_MAX-a->n)return 0;
    if(!b->n)return 1;
    if(!a->n){*a=*b;return 1;}
    uint64_t n=a->n+b->n;double d=b->mean-a->mean,ratio=(double)b->n/(double)n;
    double mean=a->mean+d*ratio,m2=a->m2+b->m2+d*d*((double)a->n*ratio);
    if(!isfinite(mean)||!isfinite(m2))return 0;
    a->n=n;a->mean=mean;a->m2=m2;return 1;
}
#endif /* MULIB_SUPPLIERLEAD_EXT_H */
