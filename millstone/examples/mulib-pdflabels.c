/* Build: cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdflabels.c -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFLABELS
#include "mulib-pdflabels.h"
#include <stdio.h>

int main(void)
{
  const mulib_pdflabels_range_t ranges[] = {
    {0, NULL, MULIB_PDFLABELS_ROMAN_LOWER, 1},
    {2, "Page ", MULIB_PDFLABELS_DECIMAL, 1}
  };
  char label[32];
  size_t page;
  for (page = 0; page < 5; ++page)
    {
      if (!mulib_pdflabels_format(ranges, 2, 5, page, label, sizeof label))
        return 1;
      printf("%zu: %s\n", page, label);
    }
  return 0;
}
