#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFBOX
#include "mulib-pdfbox.h"
#include <stdio.h>
int main(void)
{
  mulib_pdfbox_t media = {0, 0, 612, 792}, crop;
  double width, height;
  if (!mulib_pdfbox_inset(&media, 36, &crop)
      || !mulib_pdfbox_page(&media, &crop, NULL, NULL, NULL)
      || !mulib_pdfbox_size(&crop, &width, &height)) return 1;
  printf("Crop box: %.0f x %.0f units\n", width, height);
  return 0;
}
