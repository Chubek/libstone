/** @file mulib-coverage.h
 * @brief Sample masks for path fills and intersecting non-rectangular clips.
 * Static inline C11; uses the same 4x4 grid as mulib-scanline.
 */
#ifndef MULIB_COVERAGE_H
#define MULIB_COVERAGE_H
#include "mulib-scanline.h"

/* Each pixel's bit (4*sy+sx) represents its sample at
 * (x+(sx+.5)/4, y+(sy+.5)/4). Open contours are implicitly closed.
 * Supply 2*p->count crossings and box.x1-box.x0 masks. This writes a
 * complete row only on success. A zero-edge path produces an empty row. */
static inline int mulib_coverage_row(const mulib_canvas_path *p,
    mulib_fill_rule rule, mulib_box box, int row, mulib_crossing *cross,
    size_t cross_capacity, uint16_t *masks, size_t mask_capacity)
{
    size_t width;
    if (!p || !masks || !mulib_box_nonempty(box) || box.x0 < 0 ||
        box.x1 > 1000000 || row < box.y0 || row >= box.y1 ||
        (rule != MULIB_NONZERO && rule != MULIB_EVEN_ODD) ||
        p->count > 1048576 || (p->count && (!p->edges || !cross)) ||
        cross_capacity < 2 * p->count)
        return 0;
    width = (size_t)(box.x1 - box.x0);
    if (mask_capacity < width) return 0;
    for (size_t i = 0; i < p->count; ++i)
        if (!mulib_xy_valid(p->edges[i].a) ||
            !mulib_xy_valid(p->edges[i].b))
            return 0;
    memset(masks, 0, width * sizeof *masks);
    for (int sy = 0; sy < 4; ++sy) {
        double y = row + (sy + 0.5) / 4;
        size_t n = 0;
        mulib_xy origin = {0, 0};
        for (size_t i = 0; i < p->count; ++i) {
            mulib_edge e = p->edges[i];
            if (e.start) origin = e.a;
            mulib_cross_add_(e.a, e.b, y, cross, &n);
            if (!e.close && (i + 1 == p->count || p->edges[i + 1].start))
                mulib_cross_add_(e.b, origin, y, cross, &n);
        }
        if (n > 1) qsort(cross, n, sizeof *cross, mulib_cross_cmp_);
        int winding = 0;
        for (size_t i = 0; i + 1 < n; ++i) {
            winding += cross[i].direction;
            if (rule == MULIB_EVEN_ODD ? winding % 2 == 0 : winding == 0)
                continue;
            double left = fmax(box.x0, cross[i].x);
            double right = fmin(box.x1, cross[i + 1].x);
            if (right <= left) continue;
            int first = (int)ceil(4 * left - 0.5);
            int end = (int)ceil(4 * right - 0.5);
            for (int k = first; k < end; ++k)
                masks[k / 4 - box.x0] |= (uint16_t)(1u << (4 * sy + k % 4));
        }
    }
    return 1;
}

/* Intersect masks before reducing them to scalar coverage. */
static inline void mulib_coverage_intersect(uint16_t *dst,
                                             const uint16_t *src, size_t n)
{
    for (size_t i = 0; i < n; ++i) dst[i] &= src[i];
}

/* Coverage as an 8-bit value, with the same rounding as mulib-raster. */
static inline uint8_t mulib_coverage_alpha(uint16_t mask)
{
    unsigned n = 0;
    while (mask) {
        mask = (uint16_t)(mask & (mask - 1));
        ++n;
    }
    return (uint8_t)((n * 255 + 8) / 16);
}

/* Point coverage for already validated paths. Uses the same half-open
 * crossings as row coverage and is useful for transformed pattern samples. */
static inline int mulib_coverage_winding_(mulib_xy a, mulib_xy b, mulib_xy p)
{
    if ((a.y > p.y) == (b.y > p.y)) return 0;
    double x = a.x+(b.x-a.x)*((p.y-a.y)/(b.y-a.y));
    return x <= p.x ? (b.y > a.y ? 1 : -1) : 0;
}

static inline int mulib_coverage_contains(const mulib_canvas_path *path,
                                         mulib_fill_rule rule, mulib_xy p)
{
    int winding = 0;
    mulib_xy origin = {0, 0};
    for (size_t i = 0; i < path->count; ++i) {
        const mulib_edge e = path->edges[i];
        if (e.start) origin = e.a;
        winding += mulib_coverage_winding_(e.a, e.b, p);
        if (!e.close && (i+1 == path->count || path->edges[i+1].start))
            winding += mulib_coverage_winding_(e.b, origin, p);
    }
    return rule == MULIB_EVEN_ODD ? winding % 2 != 0 : winding != 0;
}
#endif
