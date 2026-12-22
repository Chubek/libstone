/** @file mulib-paint-sample.h
 * @brief Paint coordinates for axial/radial shadings and periodic cells.
 */
#ifndef MULIB_PAINT_SAMPLE_H
#define MULIB_PAINT_SAMPLE_H
#include "mulib-affine.h"

/* Find the first repetition whose local coordinate lies in [lo, hi).
 * Subsequent overlapping repetitions are at local + n*abs(step). */
static inline double mulib_tile_first(double point, double lo, double step)
{
    step = fabs(step);
    double local = fmod(point-lo, step);
    return lo + (local < 0 ? local + step : local);
}

static inline int mulib_axial_parameter(mulib_xy p, mulib_xy a, mulib_xy b,
                                       int extend0, int extend1, double *out)
{
    double dx = b.x-a.x, dy = b.y-a.y, len = hypot(dx, dy);
    if (!(len > 0)) return 0;
    double t = ((p.x-a.x)*(dx/len)+(p.y-a.y)*(dy/len))/len;
    if ((t < 0 && !extend0) || (t > 1 && !extend1)) return 0;
    *out = fmin(1, fmax(0, t));
    return 1;
}

/* The last enclosing member of the circle family supplies the sample.
 * The largest valid boundary root wins unless the allowed upper endpoint
 * already encloses the sample. Extension stops at radius zero. */
static inline int mulib_radial_parameter(mulib_xy p, mulib_xy a, double r0,
    mulib_xy b, double r1, int extend0, int extend1, double *out)
{
    double x = p.x-a.x, y = p.y-a.y, dx = b.x-a.x, dy = b.y-a.y, dr = r1-r0;
    double upper = !extend1 ? 1 : (dr < 0 ? r0/-dr : INFINITY);
    double lower = !extend0 ? 0 : (dr > 0 ? -r0/dr : -INFINITY);
    const double scale = fmax(fmax(hypot(dx, dy), fabs(dr)), fmax(hypot(x, y), r0));
    if (!(scale > 0)) return 0;
    x /= scale; y /= scale; dx /= scale; dy /= scale; dr /= scale; r0 /= scale;
    double aa = dx*dx+dy*dy-dr*dr;
    double bb = -2*(x*dx+y*dy+r0*dr);
    double cc = x*x+y*y-r0*r0;
    if (isfinite(upper)) {
        double radius = fmax(0, r0+upper*dr);
        if (hypot(x-upper*dx, y-upper*dy) <= radius) {
            *out = fmin(1, upper);
            return 1;
        }
    } else if (aa < 0 || (aa == 0 && (bb < 0 || (bb == 0 && cc <= 0)))) {
        *out = 1;
        return 1;
    }
    double roots[2];
    int count = 0;
    if (aa == 0) {
        if (bb != 0) roots[count++] = -cc/bb;
    } else {
        double disc = bb*bb-4*aa*cc;
        if (disc >= 0) {
            double q = -.5*(bb+copysign(sqrt(disc), bb));
            roots[count++] = q/aa;
            if (q != 0) roots[count++] = cc/q;
        }
    }
    double best = -INFINITY;
    for (int i = 0; i < count; ++i)
        if (isfinite(roots[i]) && roots[i] >= lower && roots[i] <= upper)
            best = fmax(best, roots[i]);
    if (!isfinite(best)) return 0;
    *out = fmin(1, fmax(0, best));
    return 1;
}
#endif
