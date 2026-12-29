/** @file mulib-messagepack-native.h
 * @brief MessagePack native item views, including binary/extensions, signed
 * integers and floating-point raw bits, without JSON conversion.
 */
#ifndef MULIB_MESSAGEPACK_NATIVE_H
#define MULIB_MESSAGEPACK_NATIVE_H
#include "mulib-binary-item.h"
static inline int
mulib_messagepack_native_scan_ (mulib_bin_cursor *c, mulib_bin_item *out,
                                unsigned depth)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  unsigned t, w = 0, ext = 0;
  uint64_t n = 0, v;
  size_t start = c->offset, body;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &t))
    return 0;
  if (t < 128)
    {
      i.kind = MULIB_BIN_UINT;
      i.number = t;
    }
  else if (t >= 224)
    {
      i.kind = MULIB_BIN_NINT;
      i.number = mulib_bin_twos (t, 1);
    }
  else if ((t & 0xf0) == 0x80)
    {
      i.kind = MULIB_BIN_MAP;
      n = t & 15;
    }
  else if ((t & 0xf0) == 0x90)
    {
      i.kind = MULIB_BIN_ARRAY;
      n = t & 15;
    }
  else if ((t & 0xe0) == 0xa0)
    {
      i.kind = MULIB_BIN_TEXT;
      n = t & 31;
    }
  else
    switch (t)
      {
      case 0xc0:
        i.kind = MULIB_BIN_NULL;
        break;
      case 0xc2:
      case 0xc3:
        i.kind = MULIB_BIN_BOOL;
        i.number = t - 0xc2;
        break;
      case 0xc4:
      case 0xc5:
      case 0xc6:
        i.kind = MULIB_BIN_BYTES;
        w = 1u << (t - 0xc4);
        break;
      case 0xc7:
      case 0xc8:
      case 0xc9:
        i.kind = MULIB_BIN_EXT;
        w = 1u << (t - 0xc7);
        ext = 1;
        break;
      case 0xca:
      case 0xcb:
        i.kind = MULIB_BIN_FLOAT;
        i.tag = t == 0xca ? 32 : 64;
        if (!mulib_bin_uint (c, (unsigned)i.tag / 8, 0, &i.number))
          return 0;
        break;
      case 0xcc:
      case 0xcd:
      case 0xce:
      case 0xcf:
        i.kind = MULIB_BIN_UINT;
        if (!mulib_bin_uint (c, 1u << (t - 0xcc), 0, &i.number))
          return 0;
        break;
      case 0xd0:
      case 0xd1:
      case 0xd2:
      case 0xd3:
        if (!mulib_bin_uint (c, 1u << (t - 0xd0), 0, &v))
          return 0;
        i.number = mulib_bin_twos (v, 1u << (t - 0xd0));
        i.kind = i.number >> 63 ? MULIB_BIN_NINT : MULIB_BIN_UINT;
        break;
      case 0xd4:
      case 0xd5:
      case 0xd6:
      case 0xd7:
      case 0xd8:
        i.kind = MULIB_BIN_EXT;
        n = UINT64_C (1) << (t - 0xd4);
        ext = 1;
        break;
      case 0xd9:
      case 0xda:
      case 0xdb:
        i.kind = MULIB_BIN_TEXT;
        w = 1u << (t - 0xd9);
        break;
      case 0xdc:
      case 0xdd:
        i.kind = MULIB_BIN_ARRAY;
        w = t == 0xdc ? 2 : 4;
        break;
      case 0xde:
      case 0xdf:
        i.kind = MULIB_BIN_MAP;
        w = t == 0xde ? 2 : 4;
        break;
      default:
        return 0;
      }
  if (w && !mulib_bin_uint (c, w, 0, &n))
    return 0;
  if (ext)
    {
      if (!mulib_bin_octet (c, &t))
        return 0;
      i.tag = t;
    }
  if (i.kind == MULIB_BIN_TEXT || i.kind == MULIB_BIN_BYTES
      || i.kind == MULIB_BIN_EXT)
    {
      if (!mulib_bin_take (c, n, &i.payload)
          || (i.kind == MULIB_BIN_TEXT
              && !mulib_utf8_validate (i.payload.data, i.payload.length)))
        return 0;
      i.number = n;
    }
  else if (i.kind == MULIB_BIN_ARRAY || i.kind == MULIB_BIN_MAP)
    {
      i.number = n;
      body = c->offset;
      if (i.kind == MULIB_BIN_MAP)
        n *= 2;
      if (n > mulib_bin_remaining (c))
        return 0;
      while (n--)
        {
          mulib_bin_item child;
          if (!mulib_messagepack_native_scan_ (c, &child, depth + 1))
            return 0;
        }
      i.payload.data = c->input.data + body;
      i.payload.length = c->offset - body;
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *out = i;
  return 1;
}
static inline int
mulib_messagepack_native_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_messagepack_native_scan_ (&p, i, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_messagepack_native_validate (const void *data, size_t n)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (data, n);
  mulib_bin_item i;
  return mulib_messagepack_native_next (&c, &i) && mulib_bin_exact (c);
}
static inline int
mulib_messagepack_native_tag_ (mulib_buffer_t *b, unsigned tag, uint64_t v,
                               unsigned width)
{
  unsigned char h[9];
  h[0] = (unsigned char)tag;
  for (unsigned j = 0; j < width; ++j)
    h[j + 1] = (unsigned char)(v >> (8 * (width - 1 - j)));
  return mulib_buffer_append (b, h, width + 1);
}
static inline int
mulib_messagepack_native_put_uint (mulib_buffer_t *b, uint64_t v)
{
  return v < 128 ? mulib_messagepack_native_tag_ (b, (unsigned)v, 0, 0)
         : v <= UINT8_MAX  ? mulib_messagepack_native_tag_ (b, 0xcc, v, 1)
         : v <= UINT16_MAX ? mulib_messagepack_native_tag_ (b, 0xcd, v, 2)
         : v <= UINT32_MAX ? mulib_messagepack_native_tag_ (b, 0xce, v, 4)
                           : mulib_messagepack_native_tag_ (b, 0xcf, v, 8);
}
static inline int
mulib_messagepack_native_put_int (mulib_buffer_t *b, int64_t v)
{
  if (v >= 0)
    return mulib_messagepack_native_put_uint (b, (uint64_t)v);
  return v >= -32 ? mulib_messagepack_native_tag_ (b, (unsigned char)v, 0, 0)
         : v >= INT8_MIN
             ? mulib_messagepack_native_tag_ (b, 0xd0, (uint64_t)v, 1)
         : v >= INT16_MIN
             ? mulib_messagepack_native_tag_ (b, 0xd1, (uint64_t)v, 2)
         : v >= INT32_MIN
             ? mulib_messagepack_native_tag_ (b, 0xd2, (uint64_t)v, 4)
             : mulib_messagepack_native_tag_ (b, 0xd3, (uint64_t)v, 8);
}
static inline int
mulib_messagepack_native_put_scalar (mulib_buffer_t *b, mulib_bin_kind k,
                                     uint64_t bits, unsigned width)
{
  if (k == MULIB_BIN_NULL)
    return mulib_messagepack_native_tag_ (b, 0xc0, 0, 0);
  if (k == MULIB_BIN_BOOL && bits <= 1)
    return mulib_messagepack_native_tag_ (b, 0xc2 + (unsigned)bits, 0, 0);
  if (k == MULIB_BIN_FLOAT
      && ((width == 32 && bits <= UINT32_MAX) || width == 64))
    return mulib_messagepack_native_tag_ (b, width == 32 ? 0xca : 0xcb, bits,
                                          width / 8);
  return 0;
}
static inline int
mulib_messagepack_native_put_container (mulib_buffer_t *b, int map,
                                        uint32_t count)
{
  return count < 16 ? mulib_messagepack_native_tag_ (
                          b, (map ? 0x80 : 0x90) | count, 0, 0)
         : count <= UINT16_MAX
             ? mulib_messagepack_native_tag_ (b, map ? 0xde : 0xdc, count, 2)
             : mulib_messagepack_native_tag_ (b, map ? 0xdf : 0xdd, count, 4);
}
/* Interpret the registered timestamp extension without changing generic
 * extension handling. Outputs are assigned only on success. */
static inline int
mulib_messagepack_native_timestamp (mulib_bin_item i, int64_t *seconds,
                                    uint32_t *nanoseconds)
{
  uint64_t sec, ns = 0;
  if (!seconds || !nanoseconds || i.kind != MULIB_BIN_EXT || i.tag != 0xff)
    return 0;
  mulib_bin_cursor c = mulib_bin_cursor_make (i.payload.data, i.payload.length);
  switch (i.payload.length)
    {
    case 4:
      if (!mulib_bin_uint (&c, 4, 0, &sec))
        return 0;
      break;
    case 8:
      if (!mulib_bin_uint (&c, 8, 0, &sec))
        return 0;
      ns = sec >> 34;
      sec &= (UINT64_C (1) << 34) - 1;
      break;
    case 12:
      if (!mulib_bin_uint (&c, 4, 0, &ns) || !mulib_bin_uint (&c, 8, 0, &sec))
        return 0;
      break;
    default:
      return 0;
    }
  if (ns >= UINT32_C (1000000000))
    return 0;
  *seconds = sec <= INT64_MAX ? (int64_t)sec : -1 - (int64_t)(UINT64_MAX - sec);
  *nanoseconds = (uint32_t)ns;
  return 1;
}
/* Returns the fixed extension marker; zero means use a variable-length form. */
static inline unsigned
mulib_messagepack_native_fixext_ (size_t n)
{
  switch (n)
    {
    case 1:
      return 0xd4;
    case 2:
      return 0xd5;
    case 4:
      return 0xd6;
    case 8:
      return 0xd7;
    case 16:
      return 0xd8;
    default:
      return 0;
    }
}
static inline int
mulib_messagepack_native_put_payload (mulib_buffer_t *b, mulib_bin_kind k,
                                      unsigned ext, const void *data, size_t n)
{
  mulib_buffer_t h = { NULL, 0, 0 };
  int ok = 0;
  if (n > UINT32_MAX || (!data && n))
    return 0;
  if (k == MULIB_BIN_TEXT)
    {
      if (!mulib_utf8_validate ((const unsigned char *)data, n))
        return 0;
      ok = n < 32
               ? mulib_messagepack_native_tag_ (&h, 0xa0 | (unsigned)n, 0, 0)
               : mulib_messagepack_native_tag_ (&h,
                                                n <= 255     ? 0xd9
                                                : n <= 65535 ? 0xda
                                                             : 0xdb,
                                                n,
                                                n <= 255     ? 1
                                                : n <= 65535 ? 2
                                                             : 4);
    }
  else if (k == MULIB_BIN_BYTES || k == MULIB_BIN_EXT)
    {
      unsigned fixed
          = k == MULIB_BIN_EXT ? mulib_messagepack_native_fixext_ (n) : 0;
      unsigned base = k == MULIB_BIN_BYTES ? 0xc4 : 0xc7;
      unsigned width = n <= UINT8_MAX ? 1 : n <= UINT16_MAX ? 2 : 4;
      ok = fixed ? mulib_messagepack_native_tag_ (&h, fixed, 0, 0)
                 : mulib_messagepack_native_tag_ (
                     &h, base + (width == 1 ? 0 : width == 2 ? 1 : 2), n, width);
      if (k == MULIB_BIN_EXT)
        ok = ok && ext <= 255 && mulib_bin_put_uint (&h, ext, 1, 0);
    }
  ok = ok && mulib_bin_join (b, h.data, h.length, data, n);
  mulib_buffer_free (&h);
  return ok;
}
/* Emits the shortest timestamp extension representation, relative to UTC. */
static inline int
mulib_messagepack_native_put_timestamp (mulib_buffer_t *b, int64_t seconds,
                                        uint32_t nanoseconds)
{
  unsigned char payload[12];
  uint64_t sec = (uint64_t)seconds;
  if (nanoseconds >= UINT32_C (1000000000))
    return 0;
  unsigned n = 8, start = 0;
  if (!nanoseconds && sec <= UINT32_MAX)
    n = 4;
  else if (sec < (UINT64_C (1) << 34))
    sec |= (uint64_t)nanoseconds << 34;
  else
    {
      for (unsigned j = 0; j < 4; ++j)
        payload[j] = (unsigned char)(nanoseconds >> (8 * (3 - j)));
      start = 4;
    }
  for (unsigned j = 0; j < n; ++j)
    payload[start + j] = (unsigned char)(sec >> (8 * (n - 1 - j)));
  return mulib_messagepack_native_put_payload (b, MULIB_BIN_EXT, 0xff,
                                               payload, start + n);
}
#endif
