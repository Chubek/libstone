/** @file mulib-pdflabels.h
 * @brief Format PDF-style page labels from caller-provided ranges.
 * ISO C11. Define MULIB_IMPL_PDFLABELS once; includes mulib-typecore.h.
 */
#ifndef MULIB_PDFLABELS_H
#define MULIB_PDFLABELS_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum mulib_pdflabels_style {
  MULIB_PDFLABELS_NONE = 0,
  MULIB_PDFLABELS_DECIMAL,
  MULIB_PDFLABELS_ROMAN_UPPER,
  MULIB_PDFLABELS_ROMAN_LOWER,
  MULIB_PDFLABELS_ALPHA_UPPER,
  MULIB_PDFLABELS_ALPHA_LOWER
} mulib_pdflabels_style_t;

/** Range beginning at zero-based page first. prefix may be NULL. For numbered
 * styles start is the positive number of the first page in the range. */
typedef struct mulib_pdflabels_range {
  size_t first;
  const char *prefix;
  mulib_pdflabels_style_t style;
  size_t start;
} mulib_pdflabels_range_t;

/** Format page into a NUL-terminated buffer. Ranges must be strictly ordered,
 * begin at page zero, and lie within page_count. Every entry is validated.
 * Numbered styles require positive start; NONE ignores start. Roman numbers
 * are limited to 1..3999. Returns 1 on success, otherwise 0 without changing
 * buffer. Inputs and output must not overlap. */
int mulib_pdflabels_format(const mulib_pdflabels_range_t *ranges, size_t count,
                           size_t page_count, size_t page, char *buffer,
                           size_t capacity);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFLABELS) && !defined(MULIB_PDFLABELS_H_IMPLEMENTED)
#define MULIB_PDFLABELS_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int
mulib_pdflabels_format(const mulib_pdflabels_range_t *ranges, size_t count,
                       size_t page_count, size_t page, char *buffer,
                       size_t capacity)
{
  static const unsigned values[] =
    {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
  static const char *const numerals[] =
    {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
  const mulib_pdflabels_range_t *r;
  size_t i, selected = 0, number = 0, prefix_len, suffix_len = 0;
  char suffix[32];
  int alphabetic = 0;
  char letter = 0;
  if (!ranges || !count || !page_count || page >= page_count || !buffer
      || !capacity || ranges[0].first != 0)
    return 0;
  for (i = 0; i < count; ++i)
    {
      if (ranges[i].first >= page_count
          || (i && ranges[i].first <= ranges[i - 1].first)
          || ranges[i].style < MULIB_PDFLABELS_NONE
          || ranges[i].style > MULIB_PDFLABELS_ALPHA_LOWER
          || (ranges[i].style != MULIB_PDFLABELS_NONE && !ranges[i].start))
        return 0;
      if (ranges[i].first <= page)
        selected = i;
    }
  r = &ranges[selected];
  prefix_len = r->prefix ? strlen(r->prefix) : 0;
  if (r->style != MULIB_PDFLABELS_NONE)
    {
      size_t offset = page - r->first;
      if (r->start > SIZE_MAX - offset)
        return 0;
      number = r->start + offset;
    }
  if (r->style == MULIB_PDFLABELS_DECIMAL)
    {
      int n = snprintf(suffix, sizeof suffix, "%zu", number);
      if (n < 0 || (size_t)n >= sizeof suffix)
        return 0;
      suffix_len = (size_t)n;
    }
  else if (r->style == MULIB_PDFLABELS_ROMAN_UPPER
           || r->style == MULIB_PDFLABELS_ROMAN_LOWER)
    {
      if (number > 3999)
        return 0;
      for (i = 0; i < sizeof values / sizeof values[0]; ++i)
        while (number >= values[i])
          {
            const char *s = numerals[i];
            while (*s)
              {
                char c = *s++;
                if (r->style == MULIB_PDFLABELS_ROMAN_LOWER)
                  c = (char)(c + ('a' - 'A'));
                suffix[suffix_len++] = c;
              }
            number -= values[i];
          }
    }
  else if (r->style == MULIB_PDFLABELS_ALPHA_UPPER
           || r->style == MULIB_PDFLABELS_ALPHA_LOWER)
    {
      alphabetic = 1;
      suffix_len = (number - 1) / 26 + 1;
      letter = (char)((r->style == MULIB_PDFLABELS_ALPHA_UPPER ? 'A' : 'a')
                      + (number - 1) % 26);
    }
  if (prefix_len >= capacity || suffix_len >= capacity - prefix_len)
    return 0;
  if (prefix_len)
    memcpy(buffer, r->prefix, prefix_len);
  if (alphabetic)
    memset(buffer + prefix_len, letter, suffix_len);
  else if (suffix_len)
    memcpy(buffer + prefix_len, suffix, suffix_len);
  buffer[prefix_len + suffix_len] = '\0';
  return 1;
}
#ifdef __cplusplus
}
#endif
#endif
