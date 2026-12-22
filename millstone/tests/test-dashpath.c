#include "mulib-dashpath.h"
#include "mulib-stroker.h"
#undef NDEBUG
#include <assert.h>

int main(void)
{
    mulib_edge in[8], out[32];
    mulib_canvas_path src = {0}, dst = {0};
    double odd[] = {2}, corner[] = {5, 2}, dots[] = {0, 1}, bad[] = {0, 0};
    src.edges = in; src.capacity = 8;
    dst.edges = out; dst.capacity = 32;
    assert(mulib_path_begin_at(&src, (mulib_xy){0, 0}));
    assert(mulib_path_segment(&src, (mulib_xy){3, 0}));
    assert(mulib_path_segment(&src, (mulib_xy){3, 3}));
    assert(mulib_path_begin_at(&src, (mulib_xy){10, 0}));
    assert(mulib_path_segment(&src, (mulib_xy){16, 0}));
    assert(mulib_dash_path(&src, corner, 2, 0, &dst));
    assert(dst.count == 3);
    assert(out[0].start && !out[1].start && out[1].b.y == 2);
    assert(out[2].start && out[2].a.x == 10 && out[2].b.x == 15);
    assert(mulib_dash_path(&src, odd, 1, 1, &dst));
    assert(out[0].a.x == 0 && out[0].b.x == 1);
    assert(out[1].start && out[1].a.x == 3 && out[1].a.y == 0);
    assert(mulib_dash_path(&src, odd, 1, -1, &dst));
    assert(out[0].a.x == 1 && out[0].b.x == 3);
    assert(!mulib_dash_path(&src, bad, 2, 0, &dst));
    assert(mulib_dash_path(&src, dots, 2, 0, &dst));
    assert(dst.count == 14 && out[0].start == MULIB_STROKE_DOT);
    assert(out[3].a.x == 3 && out[3].a.y == 0 && out[3].b.y == 3);
    assert(out[6].a.y == 3 && out[7].a.x == 10);
    assert(mulib_dash_path(&src, dots, 2, -.5, &dst));
    assert(out[0].a.x == .5 && out[0].b.x == 3);
    dst.capacity = 1;
    assert(!mulib_dash_path(&src, odd, 1, 0, &dst));
    dst.capacity = 32;
    mulib_path_reset_edges(&src);
    assert(mulib_path_begin_at(&src, (mulib_xy){0, 0}));
    assert(mulib_path_segment(&src, (mulib_xy){4, 0}));
    assert(mulib_path_segment(&src, (mulib_xy){4, 4}));
    assert(mulib_path_segment(&src, (mulib_xy){0, 4}));
    assert(mulib_path_finish_contour(&src));
    double seam[] = {6, 4}, solid[] = {20, 1};
    assert(mulib_dash_path(&src, seam, 2, 0, &dst));
    assert(dst.count == 4 && out[0].start && !out[1].start && !out[2].start);
    assert(out[1].b.x == 0 && out[1].b.y == 0 && out[2].a.x == 0 && out[2].a.y == 0);
    assert(!out[3].close);
    assert(mulib_dash_path(&src, seam, 2, 2, &dst));
    assert(out[0].start && out[0].a.x == 0 && out[0].b.x == 4 && out[1].start);
    assert(mulib_dash_path(&src, solid, 2, -20.5, &dst));
    assert(dst.count == 4 && out[0].start && out[3].close);

    mulib_path_reset_edges(&src);
    assert(mulib_path_stroke_dot(&src, (mulib_xy){2, 2}, (mulib_xy){2, 2}));
    mulib_pen pen = {2, 0, 0, 10, MULIB_CAP_BUTT, MULIB_JOIN_MITER};
    assert(mulib_stroke_outline(&src, pen, &dst) && dst.count == 0);
    pen.cap = MULIB_CAP_ROUND;
    assert(mulib_stroke_outline(&src, pen, &dst) && dst.count > 4);
    pen.cap = MULIB_CAP_SQUARE;
    assert(mulib_stroke_outline(&src, pen, &dst) && dst.count == 0);
    assert(mulib_path_stroke_dot(&src, (mulib_xy){2, 2}, (mulib_xy){3, 3}));
    assert(mulib_stroke_outline(&src, pen, &dst) && dst.count == 4);
    assert(fabs(out[0].a.x-2) < 1e-12 && fabs(out[0].a.y-2-sqrt(2)) < 1e-12);
    return 0;
}
