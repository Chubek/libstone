#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFMATRIX
#include "mulib-pdfmatrix.h"
#include <stdio.h>
int main(void)
{
  mulib_pdfmatrix_t scale, translate, combined;
  double x, y;
  if (!mulib_pdfmatrix_scale(2, 2, &scale)
      || !mulib_pdfmatrix_translate(10, 20, &translate)
      || !mulib_pdfmatrix_multiply(&translate, &scale, &combined)
      || !mulib_pdfmatrix_point(&combined, 3, 4, &x, &y)) return 1;
  printf("(3, 4) -> (%.1f, %.1f)\n", x, y);
  return 0;
}
