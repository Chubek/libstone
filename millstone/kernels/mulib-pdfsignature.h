/** @file mulib-pdfsignature.h
 * @brief Unsigned signature fields, signature dictionaries and byte ranges.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFSIGNATURE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfsignature.md for scope and limitations.
 */
#ifndef MULIB_PDFSIGNATURE_H
#define MULIB_PDFSIGNATURE_H
#include "mulib-typecore.h"
#include <math.h>
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
/** Emit an unsigned signature widget annotation. name is the field name,
 * page_object is the page object number, and the rectangle is in page points.
 * The body has no /V entry; a later signing step supplies it. */
int mulib_pdfsignature_field (const char *name, unsigned page_object,
                              int left, int bottom, int right, int top,
                              mulib_typecore_buf_t *out);
/** Emit a signature dictionary. subfilter is the bare name such as
 * "adbe.pkcs7.detached"; contents_hex is an even-length hexadecimal string
 * without angle brackets. byte_range holds the four /ByteRange integers. */
int mulib_pdfsignature_dictionary (const char *subfilter,
                                   const char *contents_hex,
                                   const size_t byte_range[4],
                                   mulib_typecore_buf_t *out);
/** Fill /ByteRange for a detached signature placeholder: bytes before the
 * placeholder, then bytes after it. Returns 1 when offset + length fits. */
int mulib_pdfsignature_byte_range (size_t file_size, size_t contents_offset,
                                   size_t contents_length,
                                   size_t byte_range[4]);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFSIGNATURE_H */
#if defined(MULIB_IMPL_PDFSIGNATURE) && !defined(MULIB_PDFSIGNATURE_H_IMPLEMENTED)
#define MULIB_PDFSIGNATURE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static int
mulib_pdfsignature_literal_ (mulib_typecore_buf_t *b, const char *text)
{
  if (!text || !mulib_typecore_byte (b, '('))
    return 0;
  for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
    {
      if (*p < 32 || *p > 126)
        return 0;
      if ((*p == '(' || *p == ')' || *p == '\\')
          && !mulib_typecore_byte (b, '\\'))
        return 0;
      if (!mulib_typecore_byte (b, *p))
        return 0;
    }
  return mulib_typecore_byte (b, ')');
}
#include "detail/mulib-pdfemit.h"
int
mulib_pdfsignature_field (const char *name, unsigned page_object, int left,
                          int bottom, int right, int top,
                          mulib_typecore_buf_t *out)
{
  mulib_typecore_buf_t b = { 0 };
  if (!name || !*name || !out || !page_object || left >= right
      || bottom >= top)
    return 0;
  int ok = mulib_typecore_text (
               &b, "<< /Type /Annot /Subtype /Widget /FT /Sig /T ")
           && mulib_pdfsignature_literal_ (&b, name)
           && mulib_pdfemit_fmt (
               &b, " /Rect [%d %d %d %d] /P %u 0 R /F 4"
                   " /MK << /BC [0 0 0] >> >>",
               left, bottom, right, top, page_object);
  return mulib_pdfemit_finish (out, &b, ok);
}
int
mulib_pdfsignature_dictionary (const char *subfilter,
                               const char *contents_hex,
                               const size_t byte_range[4],
                               mulib_typecore_buf_t *out)
{
  mulib_typecore_buf_t b = { 0 };
  size_t n = 0;
  if (!subfilter || !*subfilter || !contents_hex || !byte_range || !out)
    return 0;
  for (const unsigned char *p = (const unsigned char *)subfilter; *p; ++p)
    if (!(isalnum (*p) || *p == '.' || *p == '_' || *p == '-'))
      return 0;
  for (const unsigned char *p = (const unsigned char *)contents_hex; *p; ++p)
    {
      if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f')
            || (*p >= 'A' && *p <= 'F')))
        return 0;
      ++n;
    }
  if (n % 2)
    return 0;
  int ok = mulib_pdfemit_fmt (
               &b,
               "<< /Type /Sig /Filter /Adobe.PPKLite /SubFilter /%s"
               " /ByteRange [%zu %zu %zu %zu] /Contents <",
               subfilter, byte_range[0], byte_range[1], byte_range[2],
               byte_range[3])
           && mulib_typecore_text (&b, contents_hex)
           && mulib_typecore_text (&b, "> >>");
  return mulib_pdfemit_finish (out, &b, ok);
}
int
mulib_pdfsignature_byte_range (size_t file_size, size_t contents_offset,
                               size_t contents_length, size_t byte_range[4])
{
  if (!byte_range || !contents_length || contents_offset > file_size
      || contents_length > file_size - contents_offset)
    return 0;
  byte_range[0] = 0;
  byte_range[1] = contents_offset;
  byte_range[2] = contents_offset + contents_length;
  byte_range[3] = file_size - byte_range[2];
  return 1;
}
#ifdef __cplusplus
}
#endif
#endif
