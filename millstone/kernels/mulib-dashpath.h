/** @file mulib-dashpath.h
 * @brief Split flattened stroke contours into dashes in path units.
 *
 * Caller supplies disjoint edge storage. Phase restarts for each subpath.
 * The output includes stroke-only dots for zero-length on entries.
 * Returns zero on invalid input or exhausted capacity/work budget.
 */
#ifndef MULIB_DASHPATH_H
#define MULIB_DASHPATH_H
#include "mulib-canvas-path.h"
#include <stdint.h>

static inline void mulib_dash_reverse_(mulib_edge *edges, size_t first, size_t end)
{
    while (end-first > 1) {
        --end;
        mulib_edge swap = edges[first];
        edges[first++] = edges[end];
        edges[end] = swap;
    }
}

static inline int mulib_dash_path(const mulib_canvas_path *src,
                                  const double *dash, size_t count, double offset,
                                  mulib_canvas_path *dst)
{
    double period = 0;
    if (!src || !dst || src == dst || !dash || !count ||
        !isfinite(offset) || src->count > src->capacity ||
        (src->count && (!src->edges || !dst->edges || src->edges == dst->edges)) ||
        count > SIZE_MAX / 2 || dst->capacity > (SIZE_MAX-src->count)/4) return 0;
    const size_t n = count % 2 ? count * 2 : count;
    for (size_t i = 0; i < count; ++i) {
        if (!(dash[i] >= 0) || !isfinite(dash[i])) return 0;
        period += dash[i];
    }
    if (count % 2) period *= 2;
    if (!isfinite(period) || !(period > 0)) return 0;
    double phase = fmod(offset, period);
    if (phase < 0) phase += period;
    if (phase == period) phase = 0;
    size_t initial = 0;
    while (phase > 0 && phase >= dash[initial % count]) {
        if (++initial == n) return 0;
        phase -= dash[(initial-1) % count];
    }
    const double first_remain = dash[initial % count] - phase;
    size_t budget = 4 * dst->capacity + src->count;
    mulib_path_reset_edges(dst);
    for (size_t i = 0; i < src->count;) {
        const size_t first_edge = i;
        if (!src->edges[i].start) return 0;
        size_t k = initial, first_run = SIZE_MAX, run = SIZE_MAX, last_run = SIZE_MAX;
        double remain = first_remain;
        int closed = 0;
        do {
            const mulib_edge e = src->edges[i];
            const double dx = e.b.x-e.a.x, dy = e.b.y-e.a.y, length = hypot(dx, dy);
            if (!mulib_xy_valid(e.a) || !mulib_xy_valid(e.b) || !isfinite(length)) return 0;
            closed = e.close != 0;
            if (e.start == MULIB_STROKE_DOT) {
                if (k % 2 && remain == 0) k = (k+1) % n;
                if (!(k % 2) && !mulib_path_stroke_dot(dst, e.a, e.b)) return 0;
                ++i;
                break;
            }
            if (!(length > 0)) return 0;
            double pos = 0;
            while (pos < length) {
                if (!budget) return 0;
                --budget;
                const mulib_xy a = {e.a.x+dx*(pos/length), e.a.y+dy*(pos/length)};
                if (remain == 0) {
                    const mulib_xy direction = a.x == e.b.x && a.y == e.b.y ? e.a : e.b;
                    if (!(k % 2) && !mulib_path_stroke_dot(dst, a, direction)) return 0;
                } else {
                    const double left = length-pos, step = fmin(remain, left);
                    const double next = step == left ? length : pos+step;
                    if (!(next > pos)) return 0;
                    if (!(k % 2)) {
                        mulib_xy b = {e.a.x+dx*(next/length), e.a.y+dy*(next/length)};
                        if (next == length) b = e.b;
                        if (run == SIZE_MAX) {
                            run = dst->count;
                            if (i == first_edge && pos == 0) first_run = run;
                            if (!mulib_path_begin_at(dst, a)) return 0;
                        }
                        if (a.x == b.x && a.y == b.y) return 0;
                        if (!mulib_path_segment(dst, b)) return 0;
                        last_run = run;
                    } else {
                        last_run = SIZE_MAX;
                    }
                    remain -= step;
                    pos = next;
                    if (remain > 0) continue;
                }
                k = (k+1) % n;
                remain = dash[k % count];
                run = SIZE_MAX;
            }
            ++i;
        } while (i < src->count && !src->edges[i].start && !closed);

        if (closed && first_run != SIZE_MAX && last_run != SIZE_MAX) {
            if (last_run == first_run) {
                dst->edges[dst->count-1].close = 1;
            } else {
                /* Rotate [first run, intervening runs, last run] so that
                 * the last run continues into the first across the seam. */
                dst->edges[first_run].start = 0;
                mulib_dash_reverse_(dst->edges, first_run, last_run);
                mulib_dash_reverse_(dst->edges, last_run, dst->count);
                mulib_dash_reverse_(dst->edges, first_run, dst->count);
            }
        }
        const mulib_edge last = src->edges[i-1];
        if (last.start != MULIB_STROKE_DOT) {
            while (remain == 0) {
                if (!budget) return 0;
                --budget;
                if (!(k % 2) && !mulib_path_stroke_dot(dst, last.b, last.a)) return 0;
                k = (k+1) % n;
                remain = dash[k % count];
            }
        }
    }
    dst->open = 0;
    return 1;
}
#endif
