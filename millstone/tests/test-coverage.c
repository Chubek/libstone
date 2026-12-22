#include "mulib-coverage.h"
#undef NDEBUG
#include <assert.h>

static void rect(mulib_canvas_path *p, double x0, double y0,
                 double x1, double y1, int reverse)
{
    assert(mulib_path_begin_at(p, (mulib_xy){x0, y0}));
    if (reverse) {
        assert(mulib_path_segment(p, (mulib_xy){x0, y1}));
        assert(mulib_path_segment(p, (mulib_xy){x1, y1}));
        assert(mulib_path_segment(p, (mulib_xy){x1, y0}));
    } else {
        assert(mulib_path_segment(p, (mulib_xy){x1, y0}));
        assert(mulib_path_segment(p, (mulib_xy){x1, y1}));
        assert(mulib_path_segment(p, (mulib_xy){x0, y1}));
    }
    assert(mulib_path_finish_contour(p));
}

int main(void)
{
    mulib_edge edges[32];
    mulib_canvas_path p = {0};
    mulib_crossing cross[64];
    uint16_t masks[3], clip[3];
    uint8_t reference[3];
    mulib_box box = {0, 0, 3, 2};
    p.edges = edges;
    p.capacity = 32;
    rect(&p, 0, 0, 2, 2, 0);
    rect(&p, 0.5, 0, 1.5, 2, 0);
    assert(mulib_coverage_row(&p, MULIB_NONZERO, box, 0, cross, 64, masks, 3));
    assert(masks[0] == 0xffff && masks[1] == 0xffff && !masks[2]);
    assert(mulib_coverage_row(&p, MULIB_EVEN_ODD, box, 0, cross, 64, masks, 3));
    assert(masks[0] == 0x3333 && masks[1] == 0xcccc && !masks[2]);
    mulib_scanline(&p, MULIB_EVEN_ODD, box, 0, cross, reference);
    for (int i = 0; i < 3; ++i)
        assert(mulib_coverage_alpha(masks[i]) == (reference[i] * 255 + 8) / 16);
    for (unsigned x = 0; x < 3; ++x)
        for (unsigned sy = 0; sy < 4; ++sy)
            for (unsigned sx = 0; sx < 4; ++sx) {
                mulib_xy point = {x+(sx+.5)/4, (sy+.5)/4};
                assert(mulib_coverage_contains(&p, MULIB_EVEN_ODD, point) ==
                       ((masks[x] >> (4*sy+sx)) & 1));
            }
    mulib_path_reset_edges(&p);
    rect(&p, 0.5, 0, 1.5, 2, 0);
    assert(mulib_coverage_row(&p, MULIB_NONZERO, box, 0, cross, 64, clip, 3));
    mulib_coverage_intersect(masks, clip, 3);
    assert(!masks[0] && !masks[1] && !masks[2]);
    rect(&p, 0.5, 0, 1.5, 2, 1);
    assert(mulib_coverage_row(&p, MULIB_NONZERO, box, 0, cross, 64, masks, 3));
    assert(!masks[0] && !masks[1]);
    masks[0] = 123;
    assert(!mulib_coverage_row(&p, MULIB_NONZERO, box, 0, cross, 1, masks, 3));
    assert(masks[0] == 123);
    mulib_path_reset_edges(&p);
    assert(mulib_coverage_row(&p, MULIB_NONZERO, box, 0, NULL, 0, masks, 3));
    assert(!masks[0] && !masks[1] && !masks[2]);
    /* Open contours are closed at fill time. */
    assert(mulib_path_begin_at(&p, (mulib_xy){0, 0}));
    assert(mulib_path_segment(&p, (mulib_xy){2, 0}));
    assert(mulib_path_segment(&p, (mulib_xy){2, 2}));
    assert(mulib_coverage_row(&p, MULIB_NONZERO, box, 0, cross, 64, masks, 3));
    mulib_scanline(&p, MULIB_NONZERO, box, 0, cross, reference);
    for (int i = 0; i < 3; ++i)
        assert(mulib_coverage_alpha(masks[i]) == (reference[i] * 255 + 8) / 16);
    return 0;
}
