/** @file mulib-cbor-native.h
 * @brief Native RFC 8949 CBOR items, including byte strings,
 * tags, simple values and IEEE half/single/double bits; borrowed wire views.
 * The older mulib-cbor.h JSON API remains unchanged.
 */
#ifndef MULIB_CBOR_NATIVE_H
#define MULIB_CBOR_NATIVE_H
#include "mulib-binary-item.h"
static inline int
mulib_cbor_native_head (mulib_bin_cursor *c, unsigned *major, unsigned *ai,
                        uint64_t *v)
{
  unsigned x;
  uint64_t value = 0;
  if (!c || !major || !ai || !v)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_bin_octet (&p, &x))
    return 0;
  unsigned additional = x & 31;
  if (additional < 24)
    value = additional;
  else if (additional != 31
           && (additional > 27
               || !mulib_bin_uint (&p, 1u << (additional - 24), 0, &value)))
    return 0;
  *major = x >> 5;
  *ai = additional;
  *v = value;
  *c = p;
  return 1;
}
static inline int
mulib_cbor_native_scan_ (mulib_bin_cursor *c, mulib_bin_item *out,
                         unsigned depth)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  unsigned m, a;
  uint64_t v;
  size_t start = c->offset, body;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_cbor_native_head (c, &m, &a, &v))
    return 0;
  body = c->offset;
  i.number = v;
  i.tag = m;
  if (a == 31)
    {
      mulib_bin_item child;
      uint64_t count = 0;
      if (m < 2 || m > 5)
        return 0;
      i.kind = m == 2   ? MULIB_BIN_BYTES
               : m == 3 ? MULIB_BIN_TEXT
               : m == 4 ? MULIB_BIN_ARRAY
                        : MULIB_BIN_MAP;
      while (mulib_bin_remaining (c) && c->input.data[c->offset] != 0xff)
        {
          if (m <= 3
              && ((c->input.data[c->offset] >> 5) != m
                  || (c->input.data[c->offset] & 31) == 31))
            return 0;
          if (!mulib_cbor_native_scan_ (c, &child, depth + 1))
            return 0;
          if (m == 5)
            {
              if (!mulib_cbor_native_scan_ (c, &child, depth + 1))
                return 0;
            }
          ++count;
        }
      if (!mulib_bin_remaining (c))
        return 0;
      i.payload.data = c->input.data + body;
      i.payload.length = c->offset - body;
      ++c->offset;
      i.number = count;
      i.tag = UINT64_MAX; /* payload contains encoded chunks */
      i.encoded.data = c->input.data + start;
      i.encoded.length = c->offset - start;
      *out = i;
      return 1;
    }
  switch (m)
    {
    case 0:
      i.kind = MULIB_BIN_UINT;
      break;
    case 1:
      i.kind = MULIB_BIN_NINT;
      break;
    case 2:
    case 3:
      i.kind = m == 2 ? MULIB_BIN_BYTES : MULIB_BIN_TEXT;
      if (!mulib_bin_take (c, v, &i.payload)
          || (m == 3
              && !mulib_utf8_validate (i.payload.data, i.payload.length)))
        return 0;
      break;
    case 4:
    case 5:
    case 6:
      {
        mulib_bin_item child;
        uint64_t count = m == 6 ? 1 : v;
        i.kind = m == 4   ? MULIB_BIN_ARRAY
                 : m == 5 ? MULIB_BIN_MAP
                          : MULIB_BIN_TAG;
        if (m == 5 && count > UINT64_MAX / 2)
          return 0;
        if (m == 5)
          count *= 2;
        if (count > mulib_bin_remaining (c))
          return 0;
        while (count--)
          if (!mulib_cbor_native_scan_ (c, &child, depth + 1))
            return 0;
        i.payload.data = c->input.data + body;
        i.payload.length = c->offset - body;
        break;
      }
    case 7:
      if (a == 24 && v < 32)
        return 0;
      if (a >= 25)
        {
          i.kind = MULIB_BIN_FLOAT;
          i.tag = 1u << (a - 21);
        }
      else if (v == 20 || v == 21)
        {
          i.kind = MULIB_BIN_BOOL;
          i.number = v - 20;
        }
      else if (v == 22)
        i.kind = MULIB_BIN_NULL;
      else
        {
          i.kind = MULIB_BIN_SIMPLE;
        }
      break;
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *out = i;
  return 1;
}
static inline int
mulib_cbor_native_next (mulib_bin_cursor *c, mulib_bin_item *item)
{
  if (!c || !item)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_cbor_native_scan_ (&p, item, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_cbor_native_validate (const void *data, size_t n)
{
  mulib_bin_item i;
  mulib_bin_cursor c = mulib_bin_cursor_make (data, n);
  return mulib_cbor_native_next (&c, &i) && mulib_bin_exact (c);
}
static inline int
mulib_cbor_native_put_head (mulib_buffer_t *b, unsigned m, uint64_t v)
{
  unsigned char h[9];
  unsigned n = v < 24            ? 0
               : v <= UINT8_MAX  ? 1
               : v <= UINT16_MAX ? 2
               : v <= UINT32_MAX ? 4
                                 : 8;
  if (m > 6)
    return 0;
  h[0] = (unsigned char)((m << 5)
                         | (n == 0   ? (unsigned)v
                            : n == 1 ? 24
                            : n == 2 ? 25
                            : n == 4 ? 26
                                     : 27));
  for (unsigned j = 0; j < n; ++j)
    h[j + 1] = (unsigned char)(v >> (8 * (n - 1 - j)));
  return mulib_buffer_append (b, h, n + 1);
}
/* Byte/text strings are length delimited; map/array/tag headers can be
 * composed with further calls. Validate the final buffer before dispatch.
 */
static inline int
mulib_cbor_native_put_string (mulib_buffer_t *b, int text, const void *p,
                              size_t n)
{
  mulib_buffer_t h = { NULL, 0, 0 };
  int ok;
  if ((!p && n)
      || (text && !mulib_utf8_validate ((const unsigned char *)p, n)))
    return 0;
  ok = mulib_cbor_native_put_head (&h, text ? 3 : 2, n)
       && mulib_bin_join (b, h.data, h.length, p, n);
  mulib_buffer_free (&h);
  return ok;
}
static inline int
mulib_cbor_native_put_simple (mulib_buffer_t *b, unsigned v)
{
  unsigned char h[2];
  if (v > 255 || (v >= 24 && v < 32))
    return 0;
  h[0] = (unsigned char)(v < 24 ? (0xe0u | v) : 0xf8u);
  h[1] = (unsigned char)v;
  return mulib_buffer_append (b, h, v < 24 ? 1 : 2);
}
static inline int
mulib_cbor_native_put_float_bits (mulib_buffer_t *b, unsigned width,
                                  uint64_t bits)
{
  unsigned char h[9];
  unsigned n = width / 8;
  if ((width != 16 && width != 32 && width != 64)
      || (width < 64 && bits >= (UINT64_C (1) << width)))
    return 0;
  h[0] = (unsigned char)(width == 16 ? 0xf9 : width == 32 ? 0xfa : 0xfb);
  for (unsigned j = 0; j < n; ++j)
    h[j + 1] = (unsigned char)(bits >> (8 * (n - 1 - j)));
  return mulib_buffer_append (b, h, n + 1);
}
#endif
