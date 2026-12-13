#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFLABELS
#include "mulib-pdflabels.h"
#include <assert.h>
#include <string.h>

int main(void)
{
  mulib_pdflabels_range_t ranges[] = {
    {0, "front-", MULIB_PDFLABELS_ROMAN_LOWER, 1},
    {3, NULL, MULIB_PDFLABELS_DECIMAL, 7},
    {6, "App ", MULIB_PDFLABELS_ALPHA_UPPER, 26},
    {9, "cover", MULIB_PDFLABELS_NONE, 0}
  };
  char out[64] = "unchanged";
  assert(mulib_pdflabels_format(ranges, 4, 10, 0, out, sizeof out));
  assert(!strcmp(out, "front-i"));
  assert(mulib_pdflabels_format(ranges, 4, 10, 2, out, sizeof out));
  assert(!strcmp(out, "front-iii"));
  assert(mulib_pdflabels_format(ranges, 4, 10, 5, out, sizeof out));
  assert(!strcmp(out, "9"));
  assert(mulib_pdflabels_format(ranges, 4, 10, 6, out, sizeof out));
  assert(!strcmp(out, "App Z"));
  assert(mulib_pdflabels_format(ranges, 4, 10, 7, out, sizeof out));
  assert(!strcmp(out, "App AA"));
  assert(mulib_pdflabels_format(ranges, 4, 10, 8, out, sizeof out));
  assert(!strcmp(out, "App BB"));
  assert(mulib_pdflabels_format(ranges, 4, 10, 9, out, sizeof out));
  assert(!strcmp(out, "cover"));
  strcpy(out, "unchanged");
  assert(!mulib_pdflabels_format(ranges, 4, 10, 7, out, 6));
  assert(!strcmp(out, "unchanged"));
  assert(!mulib_pdflabels_format(ranges, 4, 10, 10, out, sizeof out));
  ranges[3].first = 6;
  assert(!mulib_pdflabels_format(ranges, 4, 10, 0, out, sizeof out));
  assert(!strcmp(out, "unchanged"));
  ranges[3].first = 9;
  ranges[0].start = 3999;
  ranges[0].style = MULIB_PDFLABELS_ROMAN_UPPER;
  assert(mulib_pdflabels_format(ranges, 4, 10, 0, out, sizeof out));
  assert(!strcmp(out, "front-MMMCMXCIX"));
  assert(!mulib_pdflabels_format(ranges, 4, 10, 1, out, sizeof out));
  assert(!strcmp(out, "front-MMMCMXCIX"));
  ranges[0].style = MULIB_PDFLABELS_ALPHA_LOWER;
  ranges[0].start = SIZE_MAX;
  assert(!mulib_pdflabels_format(ranges, 4, 10, 1, out, sizeof out));
  assert(!mulib_pdflabels_format(ranges, 4, 10, 0, out, sizeof out));
  ranges[0].start = 27;
  assert(mulib_pdflabels_format(ranges, 4, 10, 0, out, sizeof out));
  assert(!strcmp(out, "front-aa"));
  ranges[1].start = 0;
  assert(!mulib_pdflabels_format(ranges, 4, 10, 0, out, sizeof out));
  assert(!strcmp(out, "front-aa"));
  assert(!mulib_pdflabels_format(NULL, 0, 0, 0, out, sizeof out));
  return 0;
}
