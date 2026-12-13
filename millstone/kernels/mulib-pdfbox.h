/** @file mulib-pdfbox.h
 * @brief PDF page rectangle geometry. Define MULIB_IMPL_PDFBOX once.
 * Includes mulib-typecore.h; see manual/mulib-pdfbox.md.
 */
#ifndef MULIB_PDFBOX_H
#define MULIB_PDFBOX_H
#include "mulib-typecore.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
/** Lower-left and upper-right coordinates in default user-space units. */
typedef struct mulib_pdfbox { double x0, y0, x1, y1; } mulib_pdfbox_t;
/** Normalize either ordering; rejects nonfinite or zero-area rectangles. */
int mulib_pdfbox_normalize(const mulib_pdfbox_t *box, mulib_pdfbox_t *out);
/** Validate an ordered, finite, positive-area box with representable extents. */
int mulib_pdfbox_valid(const mulib_pdfbox_t *box);
/** Get width and height; outputs must be distinct. */
int mulib_pdfbox_size(const mulib_pdfbox_t *box, double *width, double *height);
/** True if inner is wholly inside outer, including coincident edges. */
int mulib_pdfbox_contains(const mulib_pdfbox_t *outer, const mulib_pdfbox_t *inner);
/** Intersection must have positive area; out may alias either input. */
int mulib_pdfbox_intersect(const mulib_pdfbox_t *a, const mulib_pdfbox_t *b,
                           mulib_pdfbox_t *out);
/** Inset each edge by a finite nonnegative amount. */
int mulib_pdfbox_inset(const mulib_pdfbox_t *box, double margin, mulib_pdfbox_t *out);
/** Validate effective page boxes: optional crop defaults to media; optional
 * bleed, trim, art default to crop and must lie inside the effective crop. */
int mulib_pdfbox_page(const mulib_pdfbox_t *media, const mulib_pdfbox_t *crop,
                      const mulib_pdfbox_t *bleed, const mulib_pdfbox_t *trim,
                      const mulib_pdfbox_t *art);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PDFBOX) && !defined(MULIB_PDFBOX_H_IMPLEMENTED)
#define MULIB_PDFBOX_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfbox_valid(const mulib_pdfbox_t *b)
{
  return b && isfinite(b->x0) && isfinite(b->y0) && isfinite(b->x1)
         && isfinite(b->y1) && b->x0 < b->x1 && b->y0 < b->y1
         && isfinite(b->x1-b->x0) && isfinite(b->y1-b->y0);
}
int mulib_pdfbox_normalize(const mulib_pdfbox_t *b, mulib_pdfbox_t *out)
{
  mulib_pdfbox_t r;
  if (!b || !out || !isfinite(b->x0) || !isfinite(b->x1)
      || !isfinite(b->y0) || !isfinite(b->y1)) return 0;
  r.x0 = fmin(b->x0,b->x1); r.x1 = fmax(b->x0,b->x1);
  r.y0 = fmin(b->y0,b->y1); r.y1 = fmax(b->y0,b->y1);
  if (!mulib_pdfbox_valid(&r)) return 0;
  *out = r; return 1;
}
int mulib_pdfbox_size(const mulib_pdfbox_t *b, double *w, double *h)
{
  double x, y;
  if (!w || !h || w == h || !mulib_pdfbox_valid(b)) return 0;
  x = b->x1-b->x0; y = b->y1-b->y0;
  *w = x; *h = y; return 1;
}
int mulib_pdfbox_contains(const mulib_pdfbox_t *outer, const mulib_pdfbox_t *inner)
{
  return mulib_pdfbox_valid(outer) && mulib_pdfbox_valid(inner)
         && inner->x0 >= outer->x0 && inner->y0 >= outer->y0
         && inner->x1 <= outer->x1 && inner->y1 <= outer->y1;
}
int mulib_pdfbox_intersect(const mulib_pdfbox_t *a, const mulib_pdfbox_t *b,
                           mulib_pdfbox_t *out)
{
  mulib_pdfbox_t r;
  if (!out || !mulib_pdfbox_valid(a) || !mulib_pdfbox_valid(b)) return 0;
  r.x0 = fmax(a->x0,b->x0); r.y0 = fmax(a->y0,b->y0);
  r.x1 = fmin(a->x1,b->x1); r.y1 = fmin(a->y1,b->y1);
  if (!mulib_pdfbox_valid(&r)) return 0;
  *out = r; return 1;
}
int mulib_pdfbox_inset(const mulib_pdfbox_t *b, double margin, mulib_pdfbox_t *out)
{
  mulib_pdfbox_t r;
  if (!out || !mulib_pdfbox_valid(b) || !isfinite(margin) || margin < 0) return 0;
  r.x0 = b->x0+margin; r.y0 = b->y0+margin;
  r.x1 = b->x1-margin; r.y1 = b->y1-margin;
  if (!mulib_pdfbox_valid(&r)) return 0;
  *out = r; return 1;
}
int mulib_pdfbox_page(const mulib_pdfbox_t *media, const mulib_pdfbox_t *crop,
                      const mulib_pdfbox_t *bleed, const mulib_pdfbox_t *trim,
                      const mulib_pdfbox_t *art)
{
  const mulib_pdfbox_t *effective = crop ? crop : media;
  return mulib_pdfbox_valid(media) && mulib_pdfbox_contains(media,effective)
         && (!bleed || mulib_pdfbox_contains(effective,bleed))
         && (!trim || mulib_pdfbox_contains(effective,trim))
         && (!art || mulib_pdfbox_contains(effective,art));
}
#ifdef __cplusplus
}
#endif
#endif
