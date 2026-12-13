/* Standalone API and allocation-failure tests. */
#include <stdlib.h>
static int fail_alloc;
static void *test_realloc(void *p, size_t n)
{
  return fail_alloc ? NULL : realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFCOLOR
#include "mulib-pdfcolor.h"
#include <assert.h>
#include <math.h>
#include <string.h>

int main(void)
{
  mulib_typecore_buf_t b = {0}, failed = {0};
  double gray[] = {0.5}, rgb[] = {0, 0.25, 1};
  double cmyk[] = {1, 0.125, 0.000001, 0.9999999};
  const char *expected = "0.5 g\n0.5 G\n0 0.25 1 rg\n0 0.25 1 RG\n"
                         "1 0.125 0.000001 1 k\n1 0.125 0.000001 1 K\n";
  size_t before;
  assert(mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_GRAY, MULIB_PDFCOLOR_FILL, gray, 1));
  assert(mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_GRAY, MULIB_PDFCOLOR_STROKE, gray, 1));
  assert(mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_FILL, rgb, 3));
  assert(mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_STROKE, rgb, 3));
  assert(mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_CMYK, MULIB_PDFCOLOR_FILL, cmyk, 4));
  assert(mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_CMYK, MULIB_PDFCOLOR_STROKE, cmyk, 4));
  assert(b.size == strlen(expected) && !memcmp(b.data, expected, b.size));
  before = b.size;
  rgb[1] = NAN;
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_FILL, rgb, 3));
  rgb[1] = INFINITY;
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_FILL, rgb, 3));
  rgb[1] = -0.01;
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_FILL, rgb, 3));
  rgb[1] = 1.01;
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_FILL, rgb, 3));
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_FILL, rgb, 2));
  assert(!mulib_pdfcolor_emit(&b, (mulib_pdfcolor_space_t)99, MULIB_PDFCOLOR_FILL, gray, 1));
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_GRAY, (mulib_pdfcolor_target_t)99, gray, 1));
  assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_GRAY, MULIB_PDFCOLOR_FILL, NULL, 1));
  assert(!mulib_pdfcolor_emit(NULL, MULIB_PDFCOLOR_GRAY, MULIB_PDFCOLOR_FILL, gray, 1));
  assert(b.size == before && !memcmp(b.data, expected, before));
  fail_alloc = 1;
  assert(!mulib_pdfcolor_emit(&failed, MULIB_PDFCOLOR_GRAY, MULIB_PDFCOLOR_FILL, gray, 1));
  assert(!failed.data && !failed.size && !failed.capacity);
  {
    unsigned char *data = b.data;
    size_t capacity = b.capacity;
    /* A valid buffer with no free capacity forces the allocator path. */
    b.capacity = b.size;
    assert(!mulib_pdfcolor_emit(&b, MULIB_PDFCOLOR_GRAY,
                                MULIB_PDFCOLOR_FILL, gray, 1));
    assert(b.data == data && b.size == before && b.capacity == before);
    assert(!memcmp(b.data, expected, before));
    b.capacity = capacity;
  }
  fail_alloc = 0;
  mulib_typecore_free(&b);
  return 0;
}
