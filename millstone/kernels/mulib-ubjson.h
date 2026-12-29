/** @file mulib-ubjson.h
 * @brief UBJSON Draft 12 scalar, array, object, count and fixed-type
 * containers. Native numeric bits and borrowed text/encoded payload spans.
 * See mulib-bjdata.h for the little-endian variant.
 */
#ifndef MULIB_UBJSON_H
#define MULIB_UBJSON_H
#include "mulib-binary-item.h"
#include "mulib-exchange-value.h"
static inline int
mulib_ubjson_int_width_ (unsigned t, int bj, int *sgn)
{
  *sgn = 1;
  switch (t)
    {
    case 'U':
      *sgn = 0;
      return 1;
    case 'i':
      return 1;
    case 'I':
      return 2;
    case 'l':
      return 4;
    case 'L':
      return 8;
    default:
      break;
    }
  if (bj)
    {
      *sgn = 0;
      switch (t)
        {
        case 'u':
          return 2;
        case 'm':
          return 4;
        case 'M':
          return 8;
        default:
          break;
        }
    }
  return 0;
}
static inline int
mulib_ubjson_length_ (mulib_bin_cursor *c, int bj, uint64_t *n)
{
  unsigned t;
  int sg, w;
  if (!mulib_bin_octet (c, &t) || !(w = mulib_ubjson_int_width_ (t, bj, &sg))
      || !mulib_bin_uint (c, (unsigned)w, bj, n))
    return 0;
  return !sg || !(*n >> (w * 8 - 1));
}
static inline int
mulib_ubjson_optimized_type_ (unsigned t, int bj)
{
  int sg;
  if (mulib_ubjson_int_width_ (t, bj, &sg))
    return 1;
  if (t == 'C' || t == 'd' || t == 'D' || (bj && (t == 'h' || t == 'B')))
    return 1;
  return !bj && (t == 'Z' || t == 'T' || t == 'F' || t == 'N' || t == 'S'
                 || t == 'H' || t == '[' || t == '{');
}
static inline int
mulib_ubjson_marker_only_ (unsigned t)
{
  return t == 'Z' || t == 'T' || t == 'F' || t == 'N';
}
static inline int
mulib_ubjson_scan_ (mulib_bin_cursor *c, mulib_bin_item *o, unsigned depth,
                    int bj, unsigned implicit)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  unsigned t = implicit;
  size_t start = c->offset, body;
  int sg, w;
  uint64_t n;
  if (depth > MULIB_BIN_MAX_DEPTH)
    return 0;
  if (!t)
    {
      do
        {
          if (!mulib_bin_octet (c, &t))
            return 0;
        }
      while (t == 'N');
    }
  i.tag = t;
  if ((w = mulib_ubjson_int_width_ (t, bj, &sg)) != 0)
    {
      if (!mulib_bin_uint (c, (unsigned)w, bj, &n))
        return 0;
      i.number = sg ? mulib_bin_twos (n, (unsigned)w) : n;
      i.kind = sg && (i.number >> 63) ? MULIB_BIN_NINT : MULIB_BIN_UINT;
    }
  else
    switch (t)
      {
      case 'Z':
        i.kind = MULIB_BIN_NULL;
        break;
      case 'N': /* An implicit no-op in a strongly typed container. */
        i.kind = MULIB_BIN_SIMPLE;
        break;
      case 'T':
      case 'F':
        i.kind = MULIB_BIN_BOOL;
        i.number = t == 'T';
        break;
      case 'h':
        if (!bj)
          return 0; /* fall through */
      case 'd':
      case 'D':
        i.kind = MULIB_BIN_FLOAT;
        i.tag = t == 'h' ? 16 : t == 'd' ? 32 : 64;
        if (!mulib_bin_uint (c, (unsigned)i.tag / 8, bj, &i.number))
          return 0;
        break;
      case 'B':
        if (!bj)
          return 0;
        i.kind = MULIB_BIN_BYTES;
        if (!mulib_bin_take (c, 1, &i.payload))
          return 0;
        i.number = 1;
        break;
      case 'C':
        i.kind = MULIB_BIN_TEXT;
        if (!mulib_bin_take (c, 1, &i.payload) || i.payload.data[0] > 127)
          return 0;
        i.number = 1;
        break;
      case 'S':
      case 'H':
        if (!mulib_ubjson_length_ (c, bj, &n)
            || !mulib_bin_take (c, n, &i.payload))
          return 0;
        if (t == 'H')
          {
            if (!mulib_ex_number_valid (i.payload.data, i.payload.length))
              return 0;
            i.kind = MULIB_BIN_EXT; /* number lexeme, without rounding */
          }
        else
          {
            if (!mulib_utf8_validate (i.payload.data, i.payload.length))
              return 0;
            i.kind = MULIB_BIN_TEXT;
          }
        i.number = n;
        break;
      case '[':
      case '{':
        {
          unsigned it = 0, end = t == '[' ? ']' : '}';
          int counted = 0;
          uint64_t count = 0;
          mulib_bin_item child;
          mulib_bin_slice key;
          i.kind = t == '[' ? MULIB_BIN_ARRAY : MULIB_BIN_MAP;
          if (mulib_bin_remaining (c) && c->input.data[c->offset] == '$')
            {
              ++c->offset;
              if (!mulib_bin_octet (c, &it)
                  || !mulib_ubjson_optimized_type_ (it, bj))
                return 0;
              if (!mulib_bin_remaining (c) || c->input.data[c->offset] != '#')
                return 0;
            }
          if (mulib_bin_remaining (c) && c->input.data[c->offset] == '#')
            {
              ++c->offset;
              counted = 1;
              if (!mulib_ubjson_length_ (c, bj, &count))
                return 0;
            }
          body = c->offset;
          i.tag = it; /* a nonzero tag means implicit element marker */
          if (counted && t == '[' && mulib_ubjson_marker_only_ (it))
            {
              if (count && depth == MULIB_BIN_MAX_DEPTH)
                return 0;
              i.number = count;
              i.payload.data = c->input.data + body;
              break;
            }
          if (counted && count > mulib_bin_remaining (c))
            return 0;
          while (!counted || i.number < count)
            {
              if (!it || t == '{')
                {
                  while (mulib_bin_remaining (c)
                         && c->input.data[c->offset] == 'N')
                    ++c->offset;
                }
              if (!counted)
                {
                  if (!mulib_bin_remaining (c))
                    return 0;
                  if (c->input.data[c->offset] == end)
                    break;
                }
              if (t == '{')
                {
                  if (!mulib_ubjson_length_ (c, bj, &n)
                      || !mulib_bin_take (c, n, &key)
                      || !mulib_utf8_validate (key.data, key.length))
                    return 0;
                  if (!it && mulib_bin_remaining (c)
                      && c->input.data[c->offset] == 'N')
                    return 0;
                }
              if (!mulib_ubjson_scan_ (c, &child, depth + 1, bj, it))
                return 0;
              ++i.number;
            }
          i.payload.data = c->input.data + body;
          i.payload.length = c->offset - body;
          if (!counted)
            ++c->offset;
          break;
        }
      default:
        return 0;
      }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *o = i;
  return 1;
}
static inline int
mulib_ubjson_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_ubjson_scan_ (&p, i, 0, 0, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_ubjson_validate (const void *p, size_t n)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  mulib_bin_item i;
  if (!mulib_ubjson_next (&c, &i))
    return 0;
  while (mulib_bin_remaining (&c) && c.input.data[c.offset] == 'N')
    ++c.offset;
  return mulib_bin_exact (c);
}
static inline int
mulib_ubjson_put_bits_ (mulib_buffer_t *b, unsigned t, int bj, uint64_t bits)
{
  int sg, w = mulib_ubjson_int_width_ (t, bj, &sg);
  unsigned char out[9];
  if (!w)
    w = t == 'd' ? 4 : t == 'D' ? 8 : (bj && t == 'h') ? 2 : 0;
  if (!w || (w < 8 && bits >= (UINT64_C (1) << (w * 8))))
    return 0;
  out[0] = (unsigned char)t;
  for (int j = 0; j < w; ++j)
    out[1 + j] = (unsigned char)(bits >> (8 * (bj ? j : w - 1 - j)));
  return mulib_buffer_append (b, out, (size_t)w + 1);
}
static inline int
mulib_ubjson_put_bits (mulib_buffer_t *b, unsigned marker, uint64_t bits)
{
  return mulib_ubjson_put_bits_ (b, marker, 0, bits);
}
static inline int
mulib_ubjson_put_int_ (mulib_buffer_t *b, int bj, int64_t v)
{
  if (v >= 0 && v <= 255)
    return mulib_ubjson_put_bits_ (b, 'U', bj, (uint64_t)v);
  if (v >= INT8_MIN && v <= INT8_MAX)
    return mulib_ubjson_put_bits_ (b, 'i', bj, (uint8_t)v);
  if (v >= INT16_MIN && v <= INT16_MAX)
    return mulib_ubjson_put_bits_ (b, 'I', bj, (uint16_t)v);
  if (v >= INT32_MIN && v <= INT32_MAX)
    return mulib_ubjson_put_bits_ (b, 'l', bj, (uint32_t)v);
  return mulib_ubjson_put_bits_ (b, 'L', bj, (uint64_t)v);
}
static inline int
mulib_ubjson_put_int (mulib_buffer_t *b, int64_t v)
{
  return mulib_ubjson_put_int_ (b, 0, v);
}
static inline int
mulib_ubjson_put_text_ (mulib_buffer_t *b, int bj, int key, const void *p,
                        size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok;
  if (n > (uint64_t)INT64_MAX || (!p && n)
      || !mulib_utf8_validate ((const unsigned char *)p, n))
    return 0;
  ok = (key || mulib_buffer_append (&tmp, "S", 1))
       && mulib_ubjson_put_int_ (&tmp, bj, (int64_t)n)
       && mulib_bin_join (b, tmp.data, tmp.length, p, n);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_ubjson_put_text (mulib_buffer_t *b, int key, const void *p, size_t n)
{
  return mulib_ubjson_put_text_ (b, 0, key, p, n);
}
static inline int
mulib_ubjson_put_number_ (mulib_buffer_t *b, int bj, const char *p, size_t n)
{
  mulib_buffer_t h = { NULL, 0, 0 };
  if (n > (uint64_t)INT64_MAX
      || !mulib_ex_number_valid ((const unsigned char *)p, n))
    return 0;
  int ok = mulib_buffer_append (&h, "H", 1)
           && mulib_ubjson_put_int_ (&h, bj, (int64_t)n)
           && mulib_bin_join (b, h.data, h.length, p, n);
  mulib_buffer_free (&h);
  return ok;
}
/* Emit an exact high-precision number from a JSON numeric lexeme. */
static inline int
mulib_ubjson_put_number (mulib_buffer_t *b, const char *p, size_t n)
{
  return mulib_ubjson_put_number_ (b, 0, p, n);
}
static inline int
mulib_ubjson_put_container_ (mulib_buffer_t *b, int bj, int object,
                             unsigned type, uint64_t count, const void *p,
                             size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  unsigned char h[4]
      = { (unsigned char)(object ? '{' : '['), '$', (unsigned char)type, '#' };
  mulib_bin_cursor c;
  mulib_bin_item i;
  if (count > (uint64_t)INT64_MAX
      || (type && !mulib_ubjson_optimized_type_ (type, bj)))
    return 0;
  int ok = mulib_buffer_append (&tmp, h, 1)
           && (!type || mulib_buffer_append (&tmp, h + 1, 2))
           && mulib_buffer_append (&tmp, h + 3, 1)
           && mulib_ubjson_put_int_ (&tmp, bj, (int64_t)count)
           && mulib_buffer_append (&tmp, p, n);
  c = mulib_bin_cursor_make (tmp.data, tmp.length);
  ok = ok && mulib_ubjson_scan_ (&c, &i, 0, bj, 0) && mulib_bin_exact (c)
       && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_ubjson_put_container (mulib_buffer_t *b, int object, unsigned type,
                            uint64_t count, const void *p, size_t n)
{
  return mulib_ubjson_put_container_ (b, 0, object, type, count, p, n);
}
#endif
