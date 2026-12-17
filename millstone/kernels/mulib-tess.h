/** @file mulib-tess.h
 * @brief Ear clipping for simple polygons in either orientation.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_TESS_H
#define MULIB_TESS_H
#include "mulib-bezier.h"
typedef struct { mulib_xy a,b,c; } mulib_triangle;
static inline double mulib_turn_(mulib_xy a,mulib_xy b,mulib_xy c)
{
    return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
}

/* Scratch holds n indices. Output has room for n-2 triangles. */
static inline int mulib_tessellate(const mulib_xy *p,size_t n,size_t *idx,
                                   mulib_triangle *out,size_t cap)
{
    if (!p||!idx||!out||n<3||n>65536||cap<n-2) return 0;
    double area=0;
    for (size_t i=0;i<n;i++) {
        if (!mulib_xy_valid(p[i])) return 0;
        idx[i]=i;
        if (i>=2) area+=mulib_turn_(p[0],p[i-1],p[i]);
    }
    if (!area) return 0;
    int sign=area>0?1:-1;
    while (n>=3) {
        size_t i;
        for (i=0;i<n;i++) {
            size_t l=(i+n-1)%n,r=(i+1)%n;
            mulib_xy a=p[idx[l]],b=p[idx[i]],c=p[idx[r]];
            if (sign*mulib_turn_(a,b,c)<=0) continue;
            size_t j;
            for (j=0;j<n;j++) {
                if (j==l||j==i||j==r) continue;
                mulib_xy q=p[idx[j]];
                if (sign*mulib_turn_(a,b,q)>=0 && sign*mulib_turn_(b,c,q)>=0 &&
                    sign*mulib_turn_(c,a,q)>=0) break;
            }
            if (j<n) continue;
            mulib_triangle t={a,b,c};
            *out++=t;
            for (j=i+1;j<n;j++) idx[j-1]=idx[j];
            break;
        }
        if (i==n) return 0;
        n--;
    }
    return 1;
}
#endif
