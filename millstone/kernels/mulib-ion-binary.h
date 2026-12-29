/** @file mulib-ion-binary.h
 * @brief Amazon Ion 1.0 binary wire item scanner and typed wire writer.
 * Preserves integer magnitudes, decimal representations, local symbol IDs,
 * typed nulls, opaque clobs/blobs, annotations and containers without JSON.
 * Symbol resolution, timestamp fractional decimals and Ion 1.1 unsupported.
 */
#ifndef MULIB_ION_BINARY_H
#define MULIB_ION_BINARY_H
#include "mulib-binary-item.h"
static inline int
mulib_ion_varuint (mulib_bin_cursor *c, uint64_t *v)
{
  if (!c || !v)
    return 0;
  mulib_bin_cursor p = *c;
  uint64_t x = 0;
  for (;;)
    {
      unsigned b;
      if (!mulib_bin_octet (&p, &b) || x > UINT64_MAX >> 7)
        return 0;
      x = (x << 7) | (b & 127);
      if (b & 128)
        {
          *c = p;
          *v = x;
          return 1;
        }
    }
}
static inline int
mulib_ion_put_varuint (mulib_buffer_t *b, uint64_t v)
{
  unsigned char h[10];
  unsigned n = 1;
  h[9] = (unsigned char)((v & 127) | 128);
  v >>= 7;
  while (v)
    {
      h[9 - n] = (unsigned char)(v & 127);
      ++n;
      v >>= 7;
    }
  return mulib_buffer_append (b, h + 10 - n, n);
}
/* Signed magnitude VarInt; negative zero is representable. */
static inline int
mulib_ion_varint (mulib_bin_cursor *c, uint64_t *mag, int *neg)
{
  if (!c || !mag || !neg)
    return 0;
  mulib_bin_cursor p = *c;
  unsigned x;
  uint64_t v;
  if (!mulib_bin_octet (&p, &x))
    return 0;
  int sign = (x & 64) != 0;
  v = x & 63;
  while (!(x & 128))
    {
      if (!mulib_bin_octet (&p, &x) || v > UINT64_MAX >> 7)
        return 0;
      v = (v << 7) | (x & 127);
    }
  *mag = v;
  *neg = sign;
  *c = p;
  return 1;
}
static inline int
mulib_ion_put_varint (mulib_buffer_t *b, uint64_t mag, int neg)
{
  unsigned char h[10];
  unsigned n = 1;
  if (neg != 0 && neg != 1)
    return 0;
  h[9] = (unsigned char)((mag & 127) | 128);
  mag >>= 7;
  while (mag)
    {
      h[9 - n] = (unsigned char)(mag & 127);
      ++n;
      mag >>= 7;
    }
  /* The high payload bit of the first octet belongs to the sign. */
  if (h[10 - n] & 64)
    {
      h[9 - n] = 0;
      ++n;
    }
  h[10 - n] |= (unsigned char)(neg ? 64 : 0);
  return mulib_buffer_append (b, h + 10 - n, n);
}
static inline int
mulib_ion_timestamp_ (mulib_bin_slice s)
{
  mulib_bin_cursor p = mulib_bin_cursor_make (s.data, s.length);
  uint64_t off, y, m = 1, d, h, min, sec;
  int neg;
  if (!mulib_ion_varint (&p, &off, &neg) || off > 1439
      || !mulib_ion_varuint (&p, &y) || !y || y > 9999)
    return 0;
  if (!mulib_bin_remaining (&p))
    return off == 0 && neg;
  if (!mulib_ion_varuint (&p, &m) || m < 1 || m > 12)
    return 0;
  if (!mulib_bin_remaining (&p))
    return off == 0 && neg;
  if (!mulib_ion_varuint (&p, &d) || !d)
    return 0;
  static const unsigned days[]
      = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  unsigned nd
      = days[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
  if (d > nd)
    return 0;
  if (!mulib_bin_remaining (&p))
    return off == 0 && neg;
  if (!mulib_ion_varuint (&p, &h) || h > 23 || !mulib_ion_varuint (&p, &min)
      || min > 59)
    return 0;
  if (!mulib_bin_remaining (&p))
    return 1;
  if (!mulib_ion_varuint (&p, &sec) || sec > 59)
    return 0;
  return mulib_bin_exact (p); /* fractional seconds deliberately rejected */
}
static inline int
mulib_ion_scan_ (mulib_bin_cursor *c, mulib_bin_item *o, unsigned depth)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  size_t start = c->offset;
  unsigned td, t, l;
  uint64_t n;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &td))
    return 0;
  t = td >> 4;
  l = td & 15;
  i.tag = t;
  if (t == 15 || (t == 14 && (l < 3 || l == 15)))
    return 0;
  if (l == 15)
    i.kind = MULIB_BIN_NULL;
  else if (t == 1)
    {
      if (l > 1)
        return 0;
      i.kind = MULIB_BIN_BOOL;
      i.number = l;
    }
  else
    {
      if (t == 4 && l != 0 && l != 4 && l != 8)
        return 0;
      n = l;
      if (l == 14 || (t == 13 && l == 1))
        {
          if (!mulib_ion_varuint (c, &n))
            return 0;
        }
      if (!mulib_bin_take (c, n, &i.payload))
        return 0;
      mulib_bin_cursor q
          = mulib_bin_cursor_make (i.payload.data, i.payload.length);
      switch (t)
        {
        case 0:
          i.kind = MULIB_BIN_SIMPLE;
          break; /* NOP */
        case 2:
        case 3:
          i.kind = t == 2 ? MULIB_BIN_UINT : MULIB_BIN_NINT;
          if (t == 3)
            {
              size_t j = 0;
              while (j < i.payload.length && !i.payload.data[j])
                ++j;
              if (j == i.payload.length)
                return 0;
            }
          if (n <= 8)
            (void)mulib_bin_uint (&q, (unsigned)n, 0, &i.number);
          break;
        case 4:
          i.kind = MULIB_BIN_FLOAT;
          if (n)
            (void)mulib_bin_uint (&q, (unsigned)n, 0, &i.number);
          break;
        case 5:
          {
            i.kind = MULIB_BIN_EXT;
            uint64_t mag;
            int neg;
            if (n && !mulib_ion_varint (&q, &mag, &neg))
              return 0;
            break;
          }
        case 6:
          i.kind = MULIB_BIN_EXT;
          if (!mulib_ion_timestamp_ (i.payload))
            return 0;
          break;
        case 7:
          i.kind = MULIB_BIN_EXT;
          if (n <= 8)
            (void)mulib_bin_uint (&q, (unsigned)n, 0, &i.number);
          break;
        case 8:
          i.kind = MULIB_BIN_TEXT;
          if (!mulib_utf8_validate (i.payload.data, i.payload.length))
            return 0;
          break;
        case 9:
        case 10:
          i.kind = MULIB_BIN_BYTES;
          break;
        case 11:
        case 12:
        case 13:
          {
            i.kind = t == 13 ? MULIB_BIN_MAP : MULIB_BIN_ARRAY;
            uint64_t id = 0, prev = 0;
            while (mulib_bin_remaining (&q))
              {
                mulib_bin_item child;
                if (t == 13 && !mulib_ion_varuint (&q, &id))
                  return 0;
                if (!mulib_ion_scan_ (&q, &child, depth + 1))
                  return 0;
                if (child.kind == MULIB_BIN_SIMPLE)
                  continue;
                if (t == 13 && l == 1)
                  {
                    if (i.number && id < prev)
                      return 0;
                    prev = id;
                  }
                ++i.number;
              }
            if (t == 13 && l == 1 && !i.number)
              return 0;
            break;
          }
        case 14:
          {
            uint64_t al, id;
            mulib_bin_slice ann;
            mulib_bin_item child;
            i.kind = MULIB_BIN_TAG;
            if (!mulib_ion_varuint (&q, &al) || !al
                || !mulib_bin_take (&q, al, &ann))
              return 0;
            mulib_bin_cursor a = mulib_bin_cursor_make (ann.data, ann.length);
            while (mulib_bin_remaining (&a))
              {
                if (!mulib_ion_varuint (&a, &id))
                  return 0;
                ++i.number;
              }
            if (!mulib_ion_scan_ (&q, &child, depth + 1)
                || child.kind == MULIB_BIN_SIMPLE
                || child.kind == MULIB_BIN_TAG || !mulib_bin_exact (q))
              return 0;
            break;
          }
        default:
          return 0;
        }
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *o = i;
  return 1;
}
static inline int
mulib_ion_binary_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_ion_scan_ (&p, i, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_ion_binary_validate (const void *p, size_t n)
{
  if (!p || n < 4 || memcmp (p, "\xe0\x01\x00\xea", 4))
    return 0;
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  c.offset = 4;
  while (mulib_bin_remaining (&c))
    {
      if (mulib_bin_remaining (&c) >= 4
          && !memcmp (c.input.data + c.offset, "\xe0\x01\x00\xea", 4))
        {
          c.offset += 4;
          continue;
        }
      mulib_bin_item i;
      if (!mulib_ion_binary_next (&c, &i))
        return 0;
    }
  return 1;
}
static inline int
mulib_ion_binary_put_version (mulib_buffer_t *b)
{
  return mulib_buffer_append (b, "\xe0\x01\x00\xea", 4);
}
static inline int
mulib_ion_binary_put_null (mulib_buffer_t *b, unsigned type)
{
  return type < 14 && mulib_bin_put_uint (b, (type << 4) | 15, 1, 0);
}
static inline int
mulib_ion_binary_put_bool (mulib_buffer_t *b, int v)
{
  return (v == 0 || v == 1)
         && mulib_bin_put_uint (b, 0x10 | (unsigned)v, 1, 0);
}
static inline int
mulib_ion_binary_put_value (mulib_buffer_t *b, unsigned type, const void *data,
                            size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  mulib_bin_cursor c;
  mulib_bin_item i;
  if (type == 1 || type >= 15)
    return 0;
  unsigned l = n >= 14 || (type == 13 && n == 1) ? 14 : (unsigned)n;
  int ok = mulib_bin_put_uint (&tmp, (type << 4) | l, 1, 0)
           && (l != 14 || mulib_ion_put_varuint (&tmp, n))
           && mulib_buffer_append (&tmp, data, n);
  c = mulib_bin_cursor_make (tmp.data, tmp.length);
  ok = ok && mulib_ion_binary_next (&c, &i) && mulib_bin_exact (c)
       && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_ion_binary_put_int (mulib_buffer_t *b, int64_t v)
{
  unsigned char h[8];
  unsigned n = 0;
  uint64_t mag = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
  while (mag)
    {
      h[7 - n] = (unsigned char)mag;
      ++n;
      mag >>= 8;
    }
  return mulib_ion_binary_put_value (b, v < 0 ? 3 : 2, h + 8 - n, n);
}
#endif
