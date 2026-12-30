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
    if(!s||!isfinite(v)||v<0||s->n==UINT64_MAX)return 0;
    mulib_supplierlead_state x=*s;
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
