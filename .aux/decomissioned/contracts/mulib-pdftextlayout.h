/** @file mulib-pdftextlayout.h
 * @brief Monospace reconstruction of positioned PDF text spans.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFTEXTLAYOUT once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdftextlayout.md for scope and limitations.
 */
#ifndef MULIB_PDFTEXTLAYOUT_H
#define MULIB_PDFTEXTLAYOUT_H
#include "mulib-typecore.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
/** A text run with a page-space baseline origin in points. */
typedef struct mulib_pdftextlayout_span
{
  double x, y;
  const char *text;
} mulib_pdftextlayout_span_t;
/** Render spans as rows of monospace text. Spans whose baselines are within
 * row_tolerance points share a row. x positions become leading spaces at
 * advance points per column. max_columns 0 means no caller-imposed cap; a
 * defensive cap of one million columns still applies. Output is appended to
 * out and is unchanged on failure. */
int mulib_pdftextlayout_monospace (const mulib_pdftextlayout_span_t *spans,
                                   size_t count, double advance,
                                   double row_tolerance, size_t max_columns,
                                   mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFTEXTLAYOUT_H */
#if defined(MULIB_IMPL_PDFTEXTLAYOUT) && !defined(MULIB_PDFTEXTLAYOUT_H_IMPLEMENTED)
#define MULIB_PDFTEXTLAYOUT_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_PDFTEXTLAYOUT_LIMIT_ ((size_t)1048576)
#define MULIB_PDFTEXTLAYOUT_BYTES_ ((size_t)67108864)
typedef struct mulib_pdftextlayout_item
{
  size_t index;
  double x, y;
} mulib_pdftextlayout_item_t;
static int
mulib_pdftextlayout_cmp_y_ (const void *a, const void *b)
{
  const mulib_pdftextlayout_item_t *l = (const mulib_pdftextlayout_item_t *)a;
  const mulib_pdftextlayout_item_t *r = (const mulib_pdftextlayout_item_t *)b;
  if (l->y > r->y)
    return -1;
  if (l->y < r->y)
    return 1;
  if (l->x < r->x)
    return -1;
  if (l->x > r->x)
    return 1;
  return l->index < r->index ? -1 : l->index > r->index;
}
static int
mulib_pdftextlayout_cmp_x_ (const void *a, const void *b)
{
  const mulib_pdftextlayout_item_t *l = (const mulib_pdftextlayout_item_t *)a;
  const mulib_pdftextlayout_item_t *r = (const mulib_pdftextlayout_item_t *)b;
  if (l->x < r->x)
    return -1;
  if (l->x > r->x)
    return 1;
  return l->index < r->index ? -1 : l->index > r->index;
}
static int
mulib_pdftextlayout_spaces_ (mulib_typecore_buf_t *b, size_t count)
{
  static const char spaces[] = "                                ";
  while (count)
    {
      size_t n = count < sizeof (spaces) - 1 ? count : sizeof (spaces) - 1;
      if (!mulib_typecore_append (b, spaces, n))
        return 0;
      count -= n;
    }
  return 1;
}
static int
mulib_pdftextlayout_text_ (mulib_typecore_buf_t *b, const char *text,
                           size_t *columns)
{
  const unsigned char *s = (const unsigned char *)text;
  size_t n = strlen (text), at = 0, used = 0;
  if (n > MULIB_PDFTEXTLAYOUT_BYTES_)
    return 0;
  while (at < n)
    {
      uint32_t cp;
      size_t start = at;
      if (!mulib_typecore_utf8 (s, n, &at, &cp) || cp < 0x20 || cp == 0x7f)
        return 0;
      if (!mulib_typecore_append (b, s + start, at - start))
        return 0;
      ++used;
    }
  *columns = used;
  return 1;
}
int
mulib_pdftextlayout_monospace (const mulib_pdftextlayout_span_t *spans,
                               size_t count, double advance,
                               double row_tolerance, size_t max_columns,
                               mulib_typecore_buf_t *out)
{
  mulib_pdftextlayout_item_t *items;
  mulib_typecore_buf_t b = { 0 };
  size_t limit;
  int ok = 1;
  if (!out || (!spans && count) || (count && (!isfinite (advance)
                                               || advance <= 0))
      || !isfinite (row_tolerance) || row_tolerance < 0 || count > 1000000)
    return 0;
  limit = max_columns && max_columns < MULIB_PDFTEXTLAYOUT_LIMIT_
              ? max_columns
              : MULIB_PDFTEXTLAYOUT_LIMIT_;
  if (!count)
    return 1;
  items = (mulib_pdftextlayout_item_t *)malloc (count * sizeof (*items));
  if (!items)
    return 0;
  for (size_t i = 0; i < count; ++i)
    {
      if (!spans[i].text || !isfinite (spans[i].x) || !isfinite (spans[i].y)
          || spans[i].x < -1000000 || spans[i].x > 1000000
          || spans[i].y < -1000000 || spans[i].y > 1000000)
        {
          ok = 0;
          goto done;
        }
      items[i].index = i;
      items[i].x = spans[i].x;
      items[i].y = spans[i].y;
    }
  qsort (items, count, sizeof (*items), mulib_pdftextlayout_cmp_y_);
  for (size_t first = 0; ok && first < count;)
    {
      size_t last = first + 1, cursor = 0;
      while (last < count
             && fabs (items[last].y - items[first].y) <= row_tolerance)
        ++last;
      qsort (items + first, last - first, sizeof (*items),
             mulib_pdftextlayout_cmp_x_);
      for (size_t i = first; ok && i < last; ++i)
        {
          double pos = items[i].x / advance;
          size_t column = 0, used = 0, base;
          if (!isfinite (pos) || pos > (double)limit)
            {
              ok = 0;
              break;
            }
          if (pos > 0)
            column = (size_t)floor (pos + 0.5);
          if (column > limit)
            {
              ok = 0;
              break;
            }
          if (column > cursor && !mulib_pdftextlayout_spaces_ (&b, column - cursor))
            {
              ok = 0;
              break;
            }
          if (!mulib_pdftextlayout_text_ (&b, spans[items[i].index].text, &used))
            {
              ok = 0;
              break;
            }
          base = column > cursor ? column : cursor;
          if (used > limit || base > limit + limit - used)
            {
              ok = 0;
              break;
            }
          cursor = base + used;
          if (b.size > MULIB_PDFTEXTLAYOUT_BYTES_)
            {
              ok = 0;
              break;
            }
        }
      if (ok && !mulib_typecore_byte (&b, '\n'))
        ok = 0;
      first = last;
    }
  if (ok)
    ok = mulib_typecore_append (out, b.data, b.size);
done:
  free (items);
  mulib_typecore_free (&b);
  return ok;
}
#undef MULIB_PDFTEXTLAYOUT_LIMIT_
#undef MULIB_PDFTEXTLAYOUT_BYTES_
#ifdef __cplusplus
}
#endif
#endif
