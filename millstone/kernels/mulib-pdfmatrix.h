/** @file mulib-pdfmatrix.h
 * @brief PDF six-number affine matrices. Define MULIB_IMPL_PDFMATRIX once.
 * Includes mulib-typecore.h; see manual/mulib-pdfmatrix.md.
 */
#ifndef MULIB_PDFMATRIX_H
#define MULIB_PDFMATRIX_H
#include "mulib-typecore.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
/** PDF matrix [a b c d e f]: (x,y) -> (a*x+c*y+e,b*x+d*y+f). */
typedef struct mulib_pdfmatrix { double a, b, c, d, e, f; } mulib_pdfmatrix_t;
/** Set identity, translation, scale, or counterclockwise rotation in radians. */
int mulib_pdfmatrix_identity(mulib_pdfmatrix_t *out);
int mulib_pdfmatrix_translate(double x, double y, mulib_pdfmatrix_t *out);
int mulib_pdfmatrix_scale(double x, double y, mulib_pdfmatrix_t *out);
int mulib_pdfmatrix_rotate(double radians, mulib_pdfmatrix_t *out);
/** Compose: result applies right first, then left. Output may alias an input. */
int mulib_pdfmatrix_multiply(const mulib_pdfmatrix_t *left,
                             const mulib_pdfmatrix_t *right,
                             mulib_pdfmatrix_t *out);
int mulib_pdfmatrix_inverse(const mulib_pdfmatrix_t *matrix,
                            mulib_pdfmatrix_t *out);
/** Transform one point. xout and yout must be distinct. */
int mulib_pdfmatrix_point(const mulib_pdfmatrix_t *matrix, double x, double y,
                          double *xout, double *yout);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PDFMATRIX) && !defined(MULIB_PDFMATRIX_H_IMPLEMENTED)
#define MULIB_PDFMATRIX_H_IMPLEMENTED
#include <float.h>
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_pdfmatrix_valid_(const mulib_pdfmatrix_t *m)
{
  return m && isfinite(m->a) && isfinite(m->b) && isfinite(m->c)
         && isfinite(m->d) && isfinite(m->e) && isfinite(m->f);
}
static int mulib_pdfmatrix_number_(long double x, double *out)
{
  if (!isfinite(x) || x > DBL_MAX || x < -DBL_MAX) return 0;
  *out = (double)x;
  return isfinite(*out);
}
int mulib_pdfmatrix_identity(mulib_pdfmatrix_t *out)
{
  const mulib_pdfmatrix_t m = {1, 0, 0, 1, 0, 0};
  if (!out) return 0;
  *out = m; return 1;
}
int mulib_pdfmatrix_translate(double x, double y, mulib_pdfmatrix_t *out)
{
  const mulib_pdfmatrix_t m = {1, 0, 0, 1, x, y};
  if (!out || !mulib_pdfmatrix_valid_(&m)) return 0;
  *out = m; return 1;
}
int mulib_pdfmatrix_scale(double x, double y, mulib_pdfmatrix_t *out)
{
  const mulib_pdfmatrix_t m = {x, 0, 0, y, 0, 0};
  if (!out || !mulib_pdfmatrix_valid_(&m)) return 0;
  *out = m; return 1;
}
int mulib_pdfmatrix_rotate(double radians, mulib_pdfmatrix_t *out)
{
  mulib_pdfmatrix_t m;
  if (!out || !isfinite(radians)) return 0;
  m.a = cos(radians); m.b = sin(radians); m.c = -m.b;
  m.d = m.a; m.e = 0; m.f = 0;
  if (!mulib_pdfmatrix_valid_(&m)) return 0;
  *out = m; return 1;
}
int mulib_pdfmatrix_multiply(const mulib_pdfmatrix_t *l,
                             const mulib_pdfmatrix_t *r,
                             mulib_pdfmatrix_t *out)
{
  mulib_pdfmatrix_t m;
  if (!out || !mulib_pdfmatrix_valid_(l) || !mulib_pdfmatrix_valid_(r))
    return 0;
  if (!mulib_pdfmatrix_number_((long double)l->a*r->a+(long double)l->c*r->b,&m.a)
      || !mulib_pdfmatrix_number_((long double)l->b*r->a+(long double)l->d*r->b,&m.b)
      || !mulib_pdfmatrix_number_((long double)l->a*r->c+(long double)l->c*r->d,&m.c)
      || !mulib_pdfmatrix_number_((long double)l->b*r->c+(long double)l->d*r->d,&m.d)
      || !mulib_pdfmatrix_number_((long double)l->a*r->e+(long double)l->c*r->f+l->e,&m.e)
      || !mulib_pdfmatrix_number_((long double)l->b*r->e+(long double)l->d*r->f+l->f,&m.f))
    return 0;
  *out = m; return 1;
}
int mulib_pdfmatrix_inverse(const mulib_pdfmatrix_t *m, mulib_pdfmatrix_t *out)
{
  long double det;
  mulib_pdfmatrix_t r;
  if (!out || !mulib_pdfmatrix_valid_(m)) return 0;
  det = (long double)m->a*m->d-(long double)m->b*m->c;
  if (!isfinite(det) || det == 0) return 0;
  if (!mulib_pdfmatrix_number_(m->d/det,&r.a)
      || !mulib_pdfmatrix_number_(-((long double)m->b)/det,&r.b)
      || !mulib_pdfmatrix_number_(-((long double)m->c)/det,&r.c)
      || !mulib_pdfmatrix_number_(m->a/det,&r.d)
      || !mulib_pdfmatrix_number_(((long double)m->c*m->f-(long double)m->d*m->e)/det,&r.e)
      || !mulib_pdfmatrix_number_(((long double)m->b*m->e-(long double)m->a*m->f)/det,&r.f))
    return 0;
  *out = r; return 1;
}
int mulib_pdfmatrix_point(const mulib_pdfmatrix_t *m, double x, double y,
                          double *xout, double *yout)
{
  double xx, yy;
  if (!xout || !yout || xout == yout || !mulib_pdfmatrix_valid_(m)
      || !isfinite(x) || !isfinite(y)) return 0;
  if (!mulib_pdfmatrix_number_((long double)m->a*x+(long double)m->c*y+m->e,&xx)
      || !mulib_pdfmatrix_number_((long double)m->b*x+(long double)m->d*y+m->f,&yy))
    return 0;
  *xout = xx; *yout = yy; return 1;
}
#ifdef __cplusplus
}
#endif
#endif
