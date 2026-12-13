#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFCOLOR
#include "mulib-pdfcolor.h"
#include <stdio.h>

int main(void)
{
  mulib_typecore_buf_t content = {0};
  const double fill[] = {0.2, 0.4, 0.8};
  const double stroke[] = {0.0};
  int ok = mulib_pdfcolor_emit(&content, MULIB_PDFCOLOR_RGB,
                               MULIB_PDFCOLOR_FILL, fill, 3)
        && mulib_pdfcolor_emit(&content, MULIB_PDFCOLOR_GRAY,
                               MULIB_PDFCOLOR_STROKE, stroke, 1);
  if (ok)
    ok = fwrite(content.data, 1, content.size, stdout) == content.size;
  mulib_typecore_free(&content);
  return ok ? 0 : 1;
}
