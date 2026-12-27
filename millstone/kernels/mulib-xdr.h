/** @file mulib-xdr.h
 * @brief RFC 4506 XDR scalar primitives, opaque/string values and zero
 * padding. Arrays, structs, enums and discriminated unions compose these
 * primitives according to their separately supplied schema.
 */
#ifndef MULIB_XDR_H
#define MULIB_XDR_H
#include "mulib-binary-item.h"
static inline int
mulib_xdr_get_word (mulib_bin_cursor *c, unsigned width, uint64_t *bits)
{
  return (width == 4 || width == 8) && mulib_bin_uint (c, width, 0, bits);
}
static inline int
mulib_xdr_put_word (mulib_buffer_t *b, unsigned width, uint64_t bits)
{
  return (width == 8 || (width == 4 && bits <= UINT32_MAX))
         && mulib_bin_put_uint (b, bits, width, 0);
}
static inline int
mulib_xdr_get_bool (mulib_bin_cursor *c, int *v)
{
  if (!c || !v)
    return 0;
  mulib_bin_cursor p = *c;
  uint64_t x;
  if (!mulib_xdr_get_word (&p, 4, &x) || x > 1)
    return 0;
  *v = (int)x;
  *c = p;
  return 1;
}
static inline int
mulib_xdr_put_bool (mulib_buffer_t *b, int v)
{
  return (v == 0 || v == 1) && mulib_xdr_put_word (b, 4, (unsigned)v);
}
static inline int
mulib_xdr_get_opaque (mulib_bin_cursor *c, int counted, size_t limit,
                      mulib_bin_slice *out)
{
  if (!c || !out)
    return 0;
  mulib_bin_cursor p = *c;
  mulib_bin_slice s, pad;
  uint64_t n = limit;
  if (counted && !mulib_xdr_get_word (&p, 4, &n))
    return 0;
  if (n > limit || !mulib_bin_take (&p, n, &s)
      || !mulib_bin_take (&p, (4 - (n & 3)) & 3, &pad))
    return 0;
  for (size_t j = 0; j < pad.length; ++j)
    if (pad.data[j])
      return 0;
  *out = s;
  *c = p;
  return 1;
}
static inline int
mulib_xdr_put_opaque (mulib_buffer_t *b, int counted, const void *p, size_t n)
{
  unsigned char zeros[3] = { 0, 0, 0 };
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = (!counted || (n <= UINT32_MAX && mulib_xdr_put_word (&tmp, 4, n)))
           && mulib_buffer_append (&tmp, p, n)
           && mulib_buffer_append (&tmp, zeros, (4 - (n & 3)) & 3)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
/* XDR's string is ASCII, not arbitrary UTF-8. */
static inline int
mulib_xdr_get_string (mulib_bin_cursor *c, size_t limit, mulib_bin_slice *out)
{
  if (!c || !out)
    return 0;
  mulib_bin_cursor p = *c;
  mulib_bin_slice s;
  if (!mulib_xdr_get_opaque (&p, 1, limit, &s))
    return 0;
  for (size_t j = 0; j < s.length; ++j)
    if (s.data[j] > 127)
      return 0;
  *out = s;
  *c = p;
  return 1;
}
static inline int
mulib_xdr_put_string (mulib_buffer_t *b, const char *p, size_t n)
{
  if (!p && n)
    return 0;
  for (size_t j = 0; j < n; ++j)
    if ((unsigned char)p[j] > 127)
      return 0;
  return mulib_xdr_put_opaque (b, 1, p, n);
}
#endif
