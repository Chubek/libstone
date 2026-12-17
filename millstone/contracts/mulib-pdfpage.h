/** @file mulib-pdfpage.h
 * @brief PDF page selection, split ranges and merge destinations.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFPAGE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfpage.md for scope and limitations.
 */
#ifndef MULIB_PDFPAGE_H
#define MULIB_PDFPAGE_H
#include "mulib-typecore.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
/** Zero-based page range: first page index and number of pages. */
typedef struct mulib_pdfpage_range { size_t first, count; } mulib_pdfpage_range_t;
/** Parse a 1-based selection such as "1-3,5,8-" into zero-based indexes.
 * page_count is the number of pages in the source document. Ranges are
 * inclusive, "-" alone selects every page, and "-3" selects pages 1..3.
 * Output order follows the specification. Returns 1 only when the complete
 * selection fits capacity; the output array is unchanged on failure. */
int mulib_pdfpage_parse(const char *spec, size_t page_count, size_t *pages,
                        size_t capacity, size_t *count);
/** Divide page_count pages into consecutive ranges of at most chunk pages.
 * Writes nothing and returns 0 when capacity cannot hold every range. */
int mulib_pdfpage_split(size_t page_count, size_t chunk,
                        mulib_pdfpage_range_t *ranges, size_t capacity,
                        size_t *count);
/** Map per-document page counts to their destination start pages. Each
 * document must contain at least one page. total receives the merged count. */
int mulib_pdfpage_merge(const size_t *counts, size_t documents, size_t *starts,
                        size_t *total);
/** Format a zero-based range as a 1-based "first-last" label. */
int mulib_pdfpage_range_label(const mulib_pdfpage_range_t *range, char *buffer,
                              size_t capacity);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFPAGE_H */
#if defined(MULIB_IMPL_PDFPAGE) && !defined(MULIB_PDFPAGE_H_IMPLEMENTED)
#define MULIB_PDFPAGE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_PDFPAGE_LIMIT_ ((size_t)10000000)
static int
mulib_pdfpage_space_(unsigned char c)
{
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'
         || c == '\v';
}
static int
mulib_pdfpage_number_(const char **cursor, size_t *value)
{
  const char *s = *cursor;
  size_t v = 0;
  int digits = 0;
  while (*s >= '0' && *s <= '9')
    {
      size_t d = (size_t)(*s - '0');
      if (v > (SIZE_MAX - d) / 10)
        return 0;
      v = v * 10 + d;
      digits = 1;
      ++s;
    }
  if (!digits)
    return 0;
  *cursor = s;
  *value = v;
  return 1;
}
int
mulib_pdfpage_parse (const char *spec, size_t page_count, size_t *pages,
                     size_t capacity, size_t *count)
{
  size_t *out, used = 0;
  const char *p;
  if (!spec || !pages || !count || !page_count || !capacity
      || page_count > MULIB_PDFPAGE_LIMIT_ || capacity > MULIB_PDFPAGE_LIMIT_)
    return 0;
  out = (size_t *)malloc (capacity * sizeof (*out));
  if (!out)
    return 0;
  p = spec;
  for (;;)
    {
      size_t first = 0, last = 0;
      int has_first = 0;
      while (mulib_pdfpage_space_ ((unsigned char)*p))
        ++p;
      if (!*p)
        break;
      if (*p != '-')
        {
          if (!mulib_pdfpage_number_ (&p, &first))
            goto fail;
          has_first = 1;
        }
      if (*p == '-')
        {
          ++p;
          if (*p >= '0' && *p <= '9')
            {
              if (!mulib_pdfpage_number_ (&p, &last))
                goto fail;
            }
          else
            last = page_count;
          if (!has_first)
            first = 1;
          if (first < 1 || last < first || last > page_count)
            goto fail;
          for (size_t page = first; page <= last; ++page)
            {
              if (used == capacity)
                goto fail;
              out[used++] = page - 1;
            }
        }
      else
        {
          if (!has_first || first < 1 || first > page_count || used == capacity)
            goto fail;
          out[used++] = first - 1;
        }
      while (mulib_pdfpage_space_ ((unsigned char)*p))
        ++p;
      if (*p == ',')
        {
          ++p;
          continue;
        }
      if (*p)
        goto fail;
      break;
    }
  if (!used)
    goto fail;
  memcpy (pages, out, used * sizeof (*pages));
  *count = used;
  free (out);
  return 1;
fail:
  free (out);
  return 0;
}
int
mulib_pdfpage_split (size_t page_count, size_t chunk,
                     mulib_pdfpage_range_t *ranges, size_t capacity,
                     size_t *count)
{
  size_t n, i;
  if (!ranges || !count || !page_count || !chunk
      || page_count > MULIB_PDFPAGE_LIMIT_)
    return 0;
  n = page_count / chunk + (page_count % chunk != 0);
  if (n > capacity)
    return 0;
  for (i = 0; i < n; ++i)
    {
      size_t first = i * chunk;
      size_t remaining = page_count - first;
      ranges[i].first = first;
      ranges[i].count = remaining < chunk ? remaining : chunk;
    }
  *count = n;
  return 1;
}
int
mulib_pdfpage_merge (const size_t *counts, size_t documents, size_t *starts,
                     size_t *total)
{
  size_t running = 0, i;
  if (!counts || !starts || !total || !documents
      || documents > MULIB_PDFPAGE_LIMIT_)
    return 0;
  for (i = 0; i < documents; ++i)
    {
      if (!counts[i] || running > SIZE_MAX - counts[i])
        return 0;
      running += counts[i];
    }
  running = 0;
  for (i = 0; i < documents; ++i)
    {
      starts[i] = running;
      running += counts[i];
    }
  *total = running;
  return 1;
}
int
mulib_pdfpage_range_label (const mulib_pdfpage_range_t *range, char *buffer,
                           size_t capacity)
{
  size_t last;
  char text[64];
  int n;
  if (!range || !buffer || !capacity || !range->count
      || range->first > SIZE_MAX - range->count)
    return 0;
  last = range->first + range->count;
  n = snprintf (text, sizeof text, "%llu-%llu",
                (unsigned long long)(range->first + 1),
                (unsigned long long)last);
  if (n < 0 || (size_t)n >= capacity)
    return 0;
  memcpy (buffer, text, (size_t)n + 1);
  return 1;
}
#undef MULIB_PDFPAGE_LIMIT_
#ifdef __cplusplus
}
#endif
#endif
