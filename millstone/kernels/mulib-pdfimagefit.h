/** @file mulib-pdfimagefit.h
 * @brief Page-fitting geometry for image placement and raster export.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFIMAGEFIT once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfimagefit.md for scope and limitations.
 */
#ifndef MULIB_PDFIMAGEFIT_H
#define MULIB_PDFIMAGEFIT_H
#include "mulib-typecore.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
/** Placement policies for a source image on a destination page. */
enum
{
  MULIB_PDFIMAGEFIT_CONTAIN = 0, /**< preserve aspect ratio, fit inside */
  MULIB_PDFIMAGEFIT_COVER = 1,   /**< preserve aspect ratio, cover box */
  MULIB_PDFIMAGEFIT_STRETCH = 2  /**< fill the box exactly */
};
/** A placed image rectangle in bottom-left-origin page points. */
typedef struct mulib_pdfimagefit_box
{
  double x, y, width, height;
} mulib_pdfimagefit_box_t;
/** Compute the destination rectangle for an image on a page inset by margin.
 * page and image dimensions are positive points. CONTAIN and COVER center the
 * result in the inset box; STRETCH uses the inset box exactly. */
int mulib_pdfimagefit_page (double page_width, double page_height,
                            double margin, double image_width,
                            double image_height, int mode,
                            mulib_pdfimagefit_box_t *out);
/** Append the content-stream operation that draws image resource ImN. */
int mulib_pdfimagefit_placement (const mulib_pdfimagefit_box_t *box,
                                 unsigned resource, mulib_typecore_buf_t *out);
/** Compute raster pixel dimensions for rendering a page at dpi. */
int mulib_pdfimagefit_raster (double page_width, double page_height,
                              unsigned dpi, size_t *pixel_width,
                              size_t *pixel_height);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFIMAGEFIT_H */
#if defined(MULIB_IMPL_PDFIMAGEFIT) && !defined(MULIB_PDFIMAGEFIT_H_IMPLEMENTED)
#define MULIB_PDFIMAGEFIT_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_PDFIMAGEFIT_MAX_ ((size_t)1000000)
static int
mulib_pdfimagefit_page_ (double value)
{
  return isfinite (value) && value > 0 && value <= 14400;
}
int
mulib_pdfimagefit_page (double page_width, double page_height, double margin,
                        double image_width, double image_height, int mode,
                        mulib_pdfimagefit_box_t *out)
{
  double inner_width, inner_height, scale, width, height, x, y;
  if (!out || !mulib_pdfimagefit_page_ (page_width)
      || !mulib_pdfimagefit_page_ (page_height) || !isfinite (margin)
      || margin < 0 || !mulib_pdfimagefit_page_ (image_width)
      || !mulib_pdfimagefit_page_ (image_height)
      || (mode != MULIB_PDFIMAGEFIT_CONTAIN && mode != MULIB_PDFIMAGEFIT_COVER
          && mode != MULIB_PDFIMAGEFIT_STRETCH))
    return 0;
  inner_width = page_width - 2 * margin;
  inner_height = page_height - 2 * margin;
  if (!(inner_width > 0) || !(inner_height > 0))
    return 0;
  if (mode == MULIB_PDFIMAGEFIT_STRETCH)
    {
      width = inner_width;
      height = inner_height;
    }
  else
    {
      double sx = inner_width / image_width;
      double sy = inner_height / image_height;
      scale = mode == MULIB_PDFIMAGEFIT_CONTAIN
                  ? (sx < sy ? sx : sy)
                  : (sx > sy ? sx : sy);
      width = image_width * scale;
      height = image_height * scale;
    }
  x = margin + (inner_width - width) / 2;
  y = margin + (inner_height - height) / 2;
  if (!isfinite (x) || !isfinite (y) || !isfinite (width)
      || !isfinite (height))
    return 0;
  out->width = width;
  out->height = height;
  out->x = x;
  out->y = y;
  return 1;
}
#include "detail/mulib-pdfemit.h"
int
mulib_pdfimagefit_placement (const mulib_pdfimagefit_box_t *box,
                             unsigned resource, mulib_typecore_buf_t *out)
{
  mulib_typecore_buf_t b = { 0 };
  if (!box || !out || !resource || !isfinite (box->x) || !isfinite (box->y)
      || !isfinite (box->width) || !isfinite (box->height) || box->width <= 0
      || box->height <= 0)
    return 0;
  int ok = mulib_pdfemit_fmt (&b, "q %.3f 0 0 %.3f %.3f %.3f cm /Im%u Do Q\n",
                              box->width, box->height, box->x, box->y, resource);
  return mulib_pdfemit_finish (out, &b, ok);
}
int
mulib_pdfimagefit_raster (double page_width, double page_height, unsigned dpi,
                          size_t *pixel_width, size_t *pixel_height)
{
  double w, h;
  if (!pixel_width || !pixel_height || !mulib_pdfimagefit_page_ (page_width)
      || !mulib_pdfimagefit_page_ (page_height) || dpi < 1 || dpi > 2400)
    return 0;
  w = ceil (page_width * (double)dpi / 72.0);
  h = ceil (page_height * (double)dpi / 72.0);
  if (!isfinite (w) || !isfinite (h) || w < 1 || h < 1
      || w > (double)MULIB_PDFIMAGEFIT_MAX_
      || h > (double)MULIB_PDFIMAGEFIT_MAX_)
    return 0;
  *pixel_width = (size_t)w;
  *pixel_height = (size_t)h;
  return 1;
}
#undef MULIB_PDFIMAGEFIT_MAX_
#ifdef __cplusplus
}
#endif
#endif
