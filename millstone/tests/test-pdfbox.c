#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFBOX
#include "mulib-pdfbox.h"
#include <assert.h>
#include <float.h>
#include <string.h>
int main(void)
{
  mulib_pdfbox_t media = {0, 0, 612, 792}, crop = {10, 20, 600, 780};
  mulib_pdfbox_t b = {40, 60, 20, 30}, r, keep;
  double w = 1, h = 2;
  assert(mulib_pdfbox_normalize(&b, &b));
  assert(b.x0 == 20 && b.y0 == 30 && b.x1 == 40 && b.y1 == 60);
  assert(mulib_pdfbox_size(&b, &w, &h) && w == 20 && h == 30);
  assert(mulib_pdfbox_contains(&media,&b));
  assert(mulib_pdfbox_contains(&media,&media));
  assert(mulib_pdfbox_page(&media,NULL,NULL,NULL,NULL));
  assert(mulib_pdfbox_page(&media,&crop,&b,&b,&b));
  assert(!mulib_pdfbox_page(&crop,&media,NULL,NULL,NULL));
  assert(!mulib_pdfbox_page(&media,&crop,&media,NULL,NULL));
  assert(!mulib_pdfbox_page(NULL,NULL,NULL,NULL,NULL));
  assert(mulib_pdfbox_intersect(&media,&crop,&r));
  assert(!memcmp(&r,&crop,sizeof r));
  b = (mulib_pdfbox_t){590, 770, 620, 800};
  assert(mulib_pdfbox_intersect(&crop,&b,&b));
  assert(b.x0 == 590 && b.y0 == 770 && b.x1 == 600 && b.y1 == 780);
  assert(mulib_pdfbox_inset(&r,10,&r));
  assert(r.x0 == 20 && r.y0 == 30 && r.x1 == 590 && r.y1 == 770);
  keep = r;
  b.x0 = 612; b.x1 = 700; b.y0 = 0; b.y1 = 10;
  assert(!mulib_pdfbox_intersect(&media,&b,&r) && !memcmp(&r,&keep,sizeof r));
  assert(!mulib_pdfbox_inset(&media,306,&r) && !memcmp(&r,&keep,sizeof r));
  assert(!mulib_pdfbox_inset(&media,-1,&r) && !memcmp(&r,&keep,sizeof r));
  assert(!mulib_pdfbox_inset(&media,INFINITY,&r) && !memcmp(&r,&keep,sizeof r));
  b.x0 = NAN;
  assert(!mulib_pdfbox_normalize(&b,&r) && !memcmp(&r,&keep,sizeof r));
  b = (mulib_pdfbox_t){1, 2, 1, 3};
  assert(!mulib_pdfbox_normalize(&b,&r) && !memcmp(&r,&keep,sizeof r));
  b.x0 = -DBL_MAX; b.x1 = DBL_MAX;
  assert(!mulib_pdfbox_valid(&b));
  assert(!mulib_pdfbox_size(&b,&w,&h) && w == 20 && h == 30);
  assert(!mulib_pdfbox_size(&media,&w,&w) && w == 20);
  assert(!mulib_pdfbox_normalize(NULL,&r));
  assert(!mulib_pdfbox_intersect(&media,&crop,NULL));
  return 0;
}
