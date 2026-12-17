/** @file mulib-affine.h
 * @brief Double precision affine composition, inversion and point transforms.
 * Static inline C11. See manual/canvas.md for contracts and limits.
 */
#ifndef MULIB_AFFINE_H
#define MULIB_AFFINE_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { double x, y; } mulib_xy;
typedef struct { double a,b,c,d,x,y; } mulib_affine;

static inline mulib_xy mulib_map_xy(mulib_affine m, mulib_xy p)
{
    mulib_xy q = {m.a*p.x+m.c*p.y+m.x, m.b*p.x+m.d*p.y+m.y};
    return q;
}

/* Apply r first, then l. */
static inline mulib_affine mulib_affine_mul(mulib_affine l, mulib_affine r)
{
    mulib_affine m = {l.a*r.a+l.c*r.b, l.b*r.a+l.d*r.b,
                      l.a*r.c+l.c*r.d, l.b*r.c+l.d*r.d,
                      l.a*r.x+l.c*r.y+l.x, l.b*r.x+l.d*r.y+l.y};
    return m;
}

static inline int mulib_affine_inverse(mulib_affine m, mulib_affine *out)
{
    double det=m.a*m.d-m.b*m.c;
    if (!out || !isfinite(det) || det==0) return 0;
    mulib_affine r={m.d/det,-m.b/det,-m.c/det,m.a/det,
                    (m.c*m.y-m.d*m.x)/det,(m.b*m.x-m.a*m.y)/det};
    if (!isfinite(r.a)||!isfinite(r.b)||!isfinite(r.c)||!isfinite(r.d)
        ||!isfinite(r.x)||!isfinite(r.y)) return 0;
    *out=r;
    return 1;
}
#endif
