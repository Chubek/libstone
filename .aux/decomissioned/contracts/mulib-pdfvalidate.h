/** @file mulib-pdfvalidate.h
 * @brief Bounded structural preflight for PDF files.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFVALIDATE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfvalidate.md for scope and limitations.
 */
#ifndef MULIB_PDFVALIDATE_H
#define MULIB_PDFVALIDATE_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
/** Findings from a bounded scan. objects counts " obj" markers and is
 * approximate; it is not an xref-derived object count. */
typedef struct mulib_pdfvalidate_report
{
  unsigned major, minor;
  size_t objects;
  int header, eof, startxref, xref_table, xref_stream, trailer, root, valid;
} mulib_pdfvalidate_report_t;
/** Parse the first %PDF-M.N header within the first 1024 bytes. */
int mulib_pdfvalidate_header (mulib_typecore_slice_t file, unsigned *major,
                              unsigned *minor);
/** Scan for header, %%EOF, startxref, xref table or stream, trailer and
 * /Root. Returns 1 when every required marker is present; report is always
 * filled. This is a preflight, not a conforming PDF/A validator. */
int mulib_pdfvalidate_scan (mulib_typecore_slice_t file,
                            mulib_pdfvalidate_report_t *report);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFVALIDATE_H */
#if defined(MULIB_IMPL_PDFVALIDATE) && !defined(MULIB_PDFVALIDATE_H_IMPLEMENTED)
#define MULIB_PDFVALIDATE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static int
mulib_pdfvalidate_find_ (mulib_typecore_slice_t file, const char *needle,
                         size_t start, size_t end, size_t *position)
{
  size_t n = strlen (needle);
  if (!file.data || !needle || !n || start > end || end > file.size
      || n > end - start)
    return 0;
  for (size_t i = start; i <= end - n; ++i)
    if (!memcmp (file.data + i, needle, n))
      {
        if (position)
          *position = i;
        return 1;
      }
  return 0;
}
static int
mulib_pdfvalidate_space_ (unsigned char c)
{
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'
         || c == '\v' || c == 0;
}
static int
mulib_pdfvalidate_size_ (mulib_typecore_slice_t file, size_t *cursor,
                         size_t *value)
{
  size_t at = *cursor, v = 0;
  int digits = 0;
  while (at < file.size && mulib_pdfvalidate_space_ (file.data[at]))
    ++at;
  while (at < file.size && file.data[at] >= '0' && file.data[at] <= '9')
    {
      size_t d = (size_t)(file.data[at] - '0');
      if (v > (SIZE_MAX - d) / 10)
        return 0;
      v = v * 10 + d;
      digits = 1;
      ++at;
    }
  if (!digits)
    return 0;
  *cursor = at;
  *value = v;
  return 1;
}
int
mulib_pdfvalidate_header (mulib_typecore_slice_t file, unsigned *major,
                          unsigned *minor)
{
  size_t limit;
  if (!file.data || !major || !minor || file.size < 8)
    return 0;
  limit = file.size < 1024 ? file.size : 1024;
  for (size_t i = 0; i + 8 <= limit; ++i)
    {
      if (memcmp (file.data + i, "%PDF-", 5)
          || file.data[i + 5] < '0' || file.data[i + 5] > '9'
          || file.data[i + 6] != '.' || file.data[i + 7] < '0'
          || file.data[i + 7] > '9')
        continue;
      *major = (unsigned)(file.data[i + 5] - '0');
      *minor = (unsigned)(file.data[i + 7] - '0');
      return 1;
    }
  return 0;
}
int
mulib_pdfvalidate_scan (mulib_typecore_slice_t file,
                        mulib_pdfvalidate_report_t *report)
{
  size_t tail, at = 0, xref = 0;
  if (!report)
    return 0;
  memset (report, 0, sizeof (*report));
  if (!file.data || file.size < 8)
    return 0;
  report->header = mulib_pdfvalidate_header (file, &report->major,
                                             &report->minor);
  tail = file.size > 4096 ? file.size - 4096 : 0;
  report->eof = mulib_pdfvalidate_find_ (file, "%%EOF", tail, file.size, NULL);
  if (mulib_pdfvalidate_find_ (file, "startxref", tail, file.size, &at))
    {
      size_t cursor = at + 9;
      if (mulib_pdfvalidate_size_ (file, &cursor, &xref) && xref < file.size)
        report->startxref = 1;
    }
  if (report->startxref)
    {
      if (xref + 4 <= file.size && !memcmp (file.data + xref, "xref", 4))
        report->xref_table = 1;
      else
        {
          size_t end = xref + 512 < file.size ? xref + 512 : file.size;
          report->xref_stream =
              mulib_pdfvalidate_find_ (file, "/Type /XRef", xref, end, NULL);
        }
      report->trailer =
          mulib_pdfvalidate_find_ (file, "trailer", xref, file.size, NULL);
      report->root =
          mulib_pdfvalidate_find_ (file, "/Root", xref, file.size, NULL);
    }
  for (size_t i = 0; i + 4 <= file.size; ++i)
    if (file.data[i] == ' ' && !memcmp (file.data + i + 1, "obj", 3))
      ++report->objects;
  report->valid = report->header && report->eof && report->startxref
                  && (report->xref_table || report->xref_stream)
                  && (report->trailer || report->xref_stream)
                  && report->root;
  return report->valid;
}
#ifdef __cplusplus
}
#endif
#endif
