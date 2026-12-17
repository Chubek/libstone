/** @file mulib-bezier.h
 * @brief Adaptive cubic subdivision with bounded output.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_BEZIER_H
#define MULIB_BEZIER_H
#include "mulib-affine.h"
static inline int mulib_xy_valid(mulib_xy p)
{
    return fabs(p.x)<=1e7 && fabs(p.y)<=1e7;
}

static inline mulib_xy mulib_midpoint(mulib_xy a, mulib_xy b)
{
    mulib_xy m={(a.x+b.x)*0.5,(a.y+b.y)*0.5};
    return m;
}

/* Maximum error from the linear Bezier with the same endpoints.
   This also detects collinear overshoots and coincident endpoints. */
static inline int mulib_cubic_split_(mulib_xy a, mulib_xy b, mulib_xy c,
    mulib_xy d, double tol, unsigned depth, mulib_xy *out, size_t cap, size_t *n)
{
    if (hypot(3*b.x-2*a.x-d.x,3*b.y-2*a.y-d.y)<=3*tol &&
        hypot(3*c.x-a.x-2*d.x,3*c.y-a.y-2*d.y)<=3*tol) {
        if (*n>=cap) return 0;
        out[(*n)++]=d;
        return 1;
    }
    if (!depth) return 0;
    mulib_xy ab=mulib_midpoint(a,b), bc=mulib_midpoint(b,c), cd=mulib_midpoint(c,d);
    mulib_xy l=mulib_midpoint(ab,bc), r=mulib_midpoint(bc,cd), m=mulib_midpoint(l,r);
    return mulib_cubic_split_(a,ab,l,m,tol,depth-1,out,cap,n) &&
           mulib_cubic_split_(m,r,cd,d,tol,depth-1,out,cap,n);
}

static inline size_t mulib_bezier_flatten(mulib_xy a,mulib_xy b,mulib_xy c,
    mulib_xy d,double tolerance,mulib_xy *out,size_t cap)
{
    size_t n=0;
    if (!out || !(tolerance>0) || !isfinite(tolerance) ||
        !mulib_xy_valid(a)||!mulib_xy_valid(b)||!mulib_xy_valid(c)||!mulib_xy_valid(d))
        return 0;
    return mulib_cubic_split_(a,b,c,d,tolerance,18,out,cap,&n) ? n : 0;
}
#endif
