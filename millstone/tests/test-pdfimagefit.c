/* Standalone API contract test for mulib-pdfimagefit. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFIMAGEFIT
#include "mulib-pdfimagefit.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int close(double a, double b) { return fabs(a - b) < 0.001; }

int main(void)
{
    mulib_pdfimagefit_box_t box;
    double page_w = 595.28, page_h = 841.89, margin = 56.69;
    assert(mulib_pdfimagefit_page(page_w, page_h, margin, 100, 200,
                                  MULIB_PDFIMAGEFIT_CONTAIN, &box));
    assert(close(box.width, 364.255) && close(box.height, 728.51));
    assert(close(box.x, 115.5125) && close(box.y, 56.69));
    assert(mulib_pdfimagefit_page(page_w, page_h, margin, 100, 200,
                                  MULIB_PDFIMAGEFIT_COVER, &box));
    assert(close(box.width, 481.9) && close(box.height, 963.8));
    assert(close(box.y, -60.955));
    assert(mulib_pdfimagefit_page(page_w, page_h, margin, 100, 200,
                                  MULIB_PDFIMAGEFIT_STRETCH, &box));
    assert(close(box.width, 481.9) && close(box.height, 728.51));
    assert(!mulib_pdfimagefit_page(page_w, page_h, margin, 0, 200,
                                   MULIB_PDFIMAGEFIT_CONTAIN, &box));
    assert(!mulib_pdfimagefit_page(page_w, page_h, 400, 100, 200,
                                   MULIB_PDFIMAGEFIT_CONTAIN, &box));
    assert(!mulib_pdfimagefit_page(page_w, page_h, margin, 100, 200, 9, &box));

    mulib_pdfimagefit_box_t placed = {10, 20, 100, 200};
    mulib_typecore_buf_t out = {0};
    assert(mulib_pdfimagefit_placement(&placed, 3, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((const char *)out.data,
                   "q 100.000 0 0 200.000 10.000 20.000 cm /Im3 Do Q\n"));
    size_t before = out.size;
    assert(!mulib_pdfimagefit_placement(&placed, 0, &out));
    assert(out.size == before);
    mulib_typecore_free(&out);

    size_t w = 0, h = 0;
    assert(mulib_pdfimagefit_raster(page_w, page_h, 72, &w, &h));
    assert(w == 596 && h == 842);
    assert(mulib_pdfimagefit_raster(page_w, page_h, 144, &w, &h));
    assert(w == 1191 && h == 1684);
    assert(!mulib_pdfimagefit_raster(page_w, page_h, 0, &w, &h));
    assert(!mulib_pdfimagefit_raster(page_w, page_h, 2401, &w, &h));
    return 0;
}
