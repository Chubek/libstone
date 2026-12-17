/** @file mulib-pdfcolor.h
 * @brief Emit PDF device color operators into a typecore buffer.
 * Define MULIB_IMPL_PDFCOLOR and MULIB_IMPL_TYPECORE in one translation unit.
 */
#ifndef MULIB_PDFCOLOR_H
#define MULIB_PDFCOLOR_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum mulib_pdfcolor_space {
  MULIB_PDFCOLOR_GRAY, MULIB_PDFCOLOR_RGB, MULIB_PDFCOLOR_CMYK
} mulib_pdfcolor_space_t;

typedef enum mulib_pdfcolor_target {
  MULIB_PDFCOLOR_FILL, MULIB_PDFCOLOR_STROKE
} mulib_pdfcolor_target_t;

/** Append one device-color operation. Components must be finite values in
 * [0,1], with count exactly 1, 3 or 4 for gray, RGB or CMYK respectively.
 * On failure the buffer, including its contents and metadata, is unchanged. */
int mulib_pdfcolor_emit(mulib_typecore_buf_t *out, mulib_pdfcolor_space_t space,
                        mulib_pdfcolor_target_t target,
                        const double *components, size_t count);

#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFCOLOR) && !defined(MULIB_PDFCOLOR_IMPLEMENTED)
#define MULIB_PDFCOLOR_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
/* Fixed-point output avoids locale-specific decimal separators and exponent
 * notation, which PDF numeric tokens do not permit. */
static size_t
mulib_pdfcolor_number_(char *p, double x)
{
  unsigned value = (unsigned)(x * 1000000.0 + 0.5);
  size_t n = 0;
  unsigned divisor = 100000;
  p[n++] = value == 1000000 ? '1' : '0';
  if (value == 1000000 || value == 0)
    return n;
  p[n++] = '.';
  while (divisor)
    {
      p[n++] = (char)('0' + value / divisor);
      value %= divisor;
      divisor /= 10;
    }
  while (p[n - 1] == '0')
    --n;
  return n;
}

int
mulib_pdfcolor_emit(mulib_typecore_buf_t *out, mulib_pdfcolor_space_t space,
                    mulib_pdfcolor_target_t target, const double *components,
                    size_t count)
{
  char text[40], op;
  size_t expected, n = 0, i;
  if (!out || !components ||
      (target != MULIB_PDFCOLOR_FILL && target != MULIB_PDFCOLOR_STROKE))
    return 0;
  switch (space)
    {
    case MULIB_PDFCOLOR_GRAY: expected = 1; op = 'g'; break;
    case MULIB_PDFCOLOR_RGB: expected = 3; op = 'r'; break;
    case MULIB_PDFCOLOR_CMYK: expected = 4; op = 'k'; break;
    default: return 0;
    }
  if (count != expected)
    return 0;
  for (i = 0; i < count; ++i)
    if (!(components[i] >= 0.0 && components[i] <= 1.0))
      return 0;
  for (i = 0; i < count; ++i)
    {
      n += mulib_pdfcolor_number_(text + n, components[i]);
      text[n++] = ' ';
    }
  if (target == MULIB_PDFCOLOR_STROKE)
    op = (char)(op - 'a' + 'A');
  text[n++] = op;
  if (space == MULIB_PDFCOLOR_RGB)
    {
      text[n++] = target == MULIB_PDFCOLOR_STROKE ? 'G' : 'g';
    }
  text[n++] = '\n';
  return mulib_typecore_append(out, text, n);
}
#ifdef __cplusplus
}
#endif
#endif
