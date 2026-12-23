#ifndef MULIB_POLYHEDRA_H
#define MULIB_POLYHEDRA_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Integer loop domains. Each row means a.x <= b.
   Initialize before use. No allocations. All coordinates and coefficients
   are int32_t. An overflowing partial sum returns MU_PH_OVERFLOW.
   Example for i <= j:
     mu_ph p;
     int32_t row[] = {1,-1};
     mu_ph_init(&p,2);
     mu_ph_add(&p,row,0);
*/
enum { MU_PH_DIM=16, MU_PH_ROWS=128 };
enum { MU_PH_OK=0, MU_PH_STOP=1, MU_PH_INVALID=-1,
       MU_PH_FULL=-2, MU_PH_OVERFLOW=-3 };
typedef struct {
    size_t dim, rows;
    int32_t a[MU_PH_ROWS][MU_PH_DIM];
    int64_t b[MU_PH_ROWS];
} mu_ph;

static inline int mu_ph_valid(const mu_ph *p) {
    return p && p->dim && p->dim<=MU_PH_DIM && p->rows<=MU_PH_ROWS;
}
static inline int mu_ph_init(mu_ph *p, size_t dim) {
    if (!p || !dim || dim>MU_PH_DIM) return MU_PH_INVALID;
    memset(p,0,sizeof *p);
    p->dim=dim;
    return MU_PH_OK;
}
static inline int mu_ph_add(mu_ph *p, const int32_t *a, int64_t b) {
    if (!mu_ph_valid(p) || !a) return MU_PH_INVALID;
    if (p->rows==MU_PH_ROWS) return MU_PH_FULL;
    memmove(p->a[p->rows],a,p->dim*sizeof *a);
    p->b[p->rows++]=b;
    return MU_PH_OK;
}
/* Output may alias either input. */
static inline int mu_ph_intersect(mu_ph *out,const mu_ph *a,const mu_ph *b) {
    if (!out || !mu_ph_valid(a) || !mu_ph_valid(b) || a->dim!=b->dim)
        return MU_PH_INVALID;
    if (a->rows+b->rows>MU_PH_ROWS) return MU_PH_FULL;
    mu_ph tmp=*a;
    for (size_t i=0;i<b->rows;i++) mu_ph_add(&tmp,b->a[i],b->b[i]);
    *out=tmp;
    return MU_PH_OK;
}
/* Returns 1 inside, 0 outside, or a negative error. */
static inline int mu_ph_contains(const mu_ph *p,const int32_t *x) {
    if (!mu_ph_valid(p) || !x) return MU_PH_INVALID;
    for (size_t i=0;i<p->rows;i++) {
        int64_t s=0;
        for (size_t j=0;j<p->dim;j++) {
            int64_t v=(int64_t)p->a[i][j]*x[j];
            if ((v>0 && s>INT64_MAX-v) || (v<0 && s<INT64_MIN-v))
                return MU_PH_OVERFLOW;
            s+=v;
        }
        if (s>p->b[i]) return 0;
    }
    return 1;
}
typedef int (*mu_ph_visit)(const int32_t *,size_t,void *);
/* Scan the inclusive box [lo,hi] in lexicographic order. Cost scales
   with box volume. Callback coordinates expire on return. Nonzero stops
   the scan. Keep the domain and bounds unchanged during traversal. */
static inline int mu_ph_each(const mu_ph *p,const int32_t *lo,
                             const int32_t *hi,mu_ph_visit visit,void *user) {
    if (!mu_ph_valid(p) || !lo || !hi || !visit) return MU_PH_INVALID;
    int32_t x[MU_PH_DIM];
    for (size_t i=0;i<p->dim;i++) {
        if (lo[i]>hi[i]) return MU_PH_OK;
        x[i]=lo[i];
    }
    for (;;) {
        int r=mu_ph_contains(p,x);
        if (r<0) return r;
        if (r && visit(x,p->dim,user)) return MU_PH_STOP;
        size_t j=p->dim;
        while (j && x[j-1]==hi[j-1]) {
            --j;
            x[j]=lo[j];
        }
        if (!j) return MU_PH_OK;
        ++x[j-1];
    }
}
#endif
