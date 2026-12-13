#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFMATRIX
#include "mulib-pdfmatrix.h"
#include <assert.h>
#include <float.h>
#include <string.h>
static int near(double a, double b) { return fabs(a-b) < 1e-10; }
int main(void)
{
  mulib_pdfmatrix_t t, s, m, inv, keep;
  double x = 7, y = 8;
  assert(mulib_pdfmatrix_identity(&m));
  assert(mulib_pdfmatrix_point(&m, 3, 4, &x, &y) && x == 3 && y == 4);
  assert(mulib_pdfmatrix_translate(10, 20, &t));
  assert(mulib_pdfmatrix_scale(2, 3, &s));
  assert(mulib_pdfmatrix_multiply(&t, &s, &m));
  assert(mulib_pdfmatrix_point(&m, 1, 2, &x, &y) && x == 12 && y == 26);
  assert(mulib_pdfmatrix_inverse(&m, &inv));
  assert(mulib_pdfmatrix_point(&inv, x, y, &x, &y) && near(x,1) && near(y,2));
  assert(mulib_pdfmatrix_multiply(&t, &s, &t));
  assert(!memcmp(&t, &m, sizeof m));
  assert(mulib_pdfmatrix_inverse(&t, &t));
  assert(mulib_pdfmatrix_multiply(&m, &t, &t));
  assert(near(t.a,1) && near(t.d,1) && near(t.e,0) && near(t.f,0));
  assert(mulib_pdfmatrix_rotate(acos(-1.0)/2, &m));
  assert(mulib_pdfmatrix_point(&m, 1, 0, &x, &y) && near(x,0) && near(y,1));
  s = (mulib_pdfmatrix_t){2, 1, 3, 4, -5, 6};
  assert(mulib_pdfmatrix_inverse(&s, &inv));
  assert(mulib_pdfmatrix_multiply(&s, &inv, &t));
  assert(near(t.a,1) && near(t.b,0) && near(t.c,0) && near(t.d,1)
         && near(t.e,0) && near(t.f,0));
  assert(mulib_pdfmatrix_scale(0, 1, &s));
  keep = m;
  assert(!mulib_pdfmatrix_inverse(&s, &m) && !memcmp(&keep,&m,sizeof m));
  assert(!mulib_pdfmatrix_scale(INFINITY, 1, &m) && !memcmp(&keep,&m,sizeof m));
  assert(!mulib_pdfmatrix_rotate(NAN, &m) && !memcmp(&keep,&m,sizeof m));
  assert(!mulib_pdfmatrix_translate(0, 0, NULL));
  assert(mulib_pdfmatrix_scale(DBL_MAX, 1, &s));
  assert(!mulib_pdfmatrix_multiply(&s, &s, &m) && !memcmp(&keep,&m,sizeof m));
  x = 7; y = 8;
  assert(!mulib_pdfmatrix_point(&s, 2, 0, &x, &y) && x == 7 && y == 8);
  assert(!mulib_pdfmatrix_point(&s, NAN, 0, &x, &y) && x == 7 && y == 8);
  assert(!mulib_pdfmatrix_point(&s, 1, 0, &x, &x) && x == 7);
  assert(mulib_pdfmatrix_scale(DBL_MIN, DBL_MIN, &s));
  s.e = DBL_MAX;
  assert(!mulib_pdfmatrix_inverse(&s, &m) && !memcmp(&keep,&m,sizeof m));
  s.a = NAN;
  assert(!mulib_pdfmatrix_inverse(&s, &m) && !memcmp(&keep,&m,sizeof m));
  return 0;
}
