/** @file mulib-binn.h
 * @brief Binn v3 native item views, list/map/object validation, numeric,
 * text/blob and user-defined scalar storage types. Uses current upstream
 * compressed signed map key representation rather than obsolete fixed IDs.
 */
#ifndef MULIB_BINN_H
#define MULIB_BINN_H
#include "mulib-binary-item.h"
static inline int
mulib_binn_length_ (mulib_bin_cursor *c, uint64_t *n)
{
  unsigned x;
  uint64_t v;
  if (!mulib_bin_octet (c, &x))
    return 0;
  if (!(x & 128))
    {
      *n = x;
      return 1;
    }
  if (!mulib_bin_uint (c, 3, 0, &v))
    return 0;
  *n = ((uint64_t)(x & 127) << 24) | v;
  return 1;
}
static inline int
mulib_binn_put_length_ (mulib_buffer_t *b, uint64_t n)
{
  return n <= 127 ? mulib_bin_put_uint (b, n, 1, 0)
         : n <= INT32_MAX
             ? mulib_bin_put_uint (b, n | UINT64_C (0x80000000), 4, 0)
             : 0;
}
static inline int
mulib_binn_get_id (mulib_bin_cursor *c, int32_t *id)
{
  if (!c || !id)
    return 0;
  mulib_bin_cursor p = *c;
  unsigned x, w, neg;
  uint64_t v;
  if (!mulib_bin_octet (&p, &x))
    return 0;
  if (!(x & 128))
    {
      neg = x & 64;
      v = x & 63;
    }
  else if (x == 0xe0)
    {
      if (!mulib_bin_uint (&p, 4, 0, &v))
        return 0;
      *id = v <= INT32_MAX ? (int32_t)v : -1 - (int32_t)(UINT32_MAX - v);
      *c = p;
      return 1;
    }
  else if (x < 0xe0)
    {
      neg = x & 16;
      w = ((x & 0x60) >> 5) + 1;
      if (!mulib_bin_uint (&p, w, 0, &v))
        return 0;
      v |= (uint64_t)(x & 15) << (w * 8);
    }
  else
    return 0;
  *id = neg ? -(int32_t)v : (int32_t)v;
  *c = p;
  return 1;
}
static inline int
mulib_binn_put_id (mulib_buffer_t *b, int32_t id)
{
  uint32_t v = id < 0 ? 0u - (uint32_t)id : (uint32_t)id;
  unsigned neg = id < 0 ? 1 : 0;
  unsigned char h[5];
  unsigned n;
  if (v <= 63)
    {
      h[0] = (unsigned char)((neg << 6) | v);
      n = 1;
    }
  else if (v <= 0xfffffff)
    {
      unsigned w = v <= 0xfff ? 1 : v <= 0xfffff ? 2 : 3;
      h[0] = (unsigned char)(0x80 | ((w - 1) << 5) | (neg << 4)
                             | (v >> (8 * w)));
      for (unsigned j = 0; j < w; ++j)
        h[j + 1] = (unsigned char)(v >> (8 * (w - 1 - j)));
      n = w + 1;
    }
  else
    {
      h[0] = 0xe0;
      for (unsigned j = 0; j < 4; ++j)
        h[j + 1] = (unsigned char)((uint32_t)id >> (8 * (3 - j)));
      n = 5;
    }
  return mulib_buffer_append (b, h, n);
}
static inline int
mulib_binn_get_key (mulib_bin_cursor *c, mulib_bin_slice *s)
{
  if (!c || !s)
    return 0;
  mulib_bin_cursor p = *c;
  unsigned n;
  mulib_bin_slice x;
  if (!mulib_bin_octet (&p, &n) || !mulib_bin_take (&p, n, &x)
      || !mulib_utf8_validate (x.data, x.length))
    return 0;
  *s = x;
  *c = p;
  return 1;
}
static inline int
mulib_binn_put_key (mulib_buffer_t *b, const void *p, size_t n)
{
  unsigned char h = (unsigned char)n;
  return n <= 255 && (!n || p)
         && mulib_utf8_validate ((const unsigned char *)p, n)
         && mulib_bin_join (b, &h, 1, p, n);
}
static inline int
mulib_binn_scan_ (mulib_bin_cursor *c, mulib_bin_item *o, unsigned depth)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  size_t start = c->offset, body;
  unsigned x, t, storage, w;
  uint64_t n;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &x))
    return 0;
  t = x;
  storage = x >> 5;
  if (x & 16)
    {
      if (!mulib_bin_octet (c, &x))
        return 0;
      t = (t << 8) | x;
    }
  i.tag = t;
  i.kind = MULIB_BIN_EXT;
  if (storage == 0)
    {
      if (t == 0)
        i.kind = MULIB_BIN_NULL;
      else if (t == 1 || t == 2)
        {
          i.kind = MULIB_BIN_BOOL;
          i.number = t == 1;
        }
    }
  else if (storage <= 4)
    {
      w = 1u << (storage - 1);
      body = c->offset;
      if (!mulib_bin_uint (c, w, 0, &i.number))
        return 0;
      i.payload.data = c->input.data + body;
      i.payload.length = w;
      if (!(t & 16) && t <= 0xff)
        {
          if ((t & 15) == 0)
            i.kind = MULIB_BIN_UINT;
          else if ((t & 15) == 1)
            {
              i.number = mulib_bin_twos (i.number, w);
              i.kind = i.number >> 63 ? MULIB_BIN_NINT : MULIB_BIN_UINT;
            }
          else if ((t & 15) == 2 && w >= 4)
            {
              i.kind = MULIB_BIN_FLOAT;
              i.tag = w * 8;
            }
        }
    }
  else if (storage <= 6)
    {
      if (!mulib_binn_length_ (c, &n) || !mulib_bin_take (c, n, &i.payload))
        return 0;
      i.number = n;
      if (storage == 5)
        {
          if (!mulib_bin_octet (c, &x) || x
              || !mulib_utf8_validate (i.payload.data, i.payload.length))
            return 0;
          i.kind = MULIB_BIN_TEXT;
        }
      else
        i.kind = MULIB_BIN_BYTES;
    }
  else
    {
      mulib_bin_slice rest, key;
      mulib_bin_item child;
      int32_t id;
      if (t < 0xe0 || t > 0xe2 || !mulib_binn_length_ (c, &n)
          || n < c->offset - start
          || !mulib_bin_take (c, n - (c->offset - start), &rest))
        return 0;
      mulib_bin_cursor q = mulib_bin_cursor_make (rest.data, rest.length);
      if (!mulib_binn_length_ (&q, &n) || n > mulib_bin_remaining (&q))
        return 0;
      i.number = n;
      i.kind = t == 0xe0 ? MULIB_BIN_ARRAY : MULIB_BIN_MAP;
      body = q.offset;
      while (n--)
        {
          if (t == 0xe1 && !mulib_binn_get_id (&q, &id))
            return 0;
          if (t == 0xe2 && !mulib_binn_get_key (&q, &key))
            return 0;
          if (!mulib_binn_scan_ (&q, &child, depth + 1))
            return 0;
        }
      if (!mulib_bin_exact (q))
        return 0;
      i.payload.data = q.input.data + body;
      i.payload.length = q.offset - body;
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *o = i;
  return 1;
}
static inline int
mulib_binn_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_binn_scan_ (&p, i, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_binn_validate (const void *p, size_t n)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  mulib_bin_item i;
  return mulib_binn_next (&c, &i) && mulib_bin_exact (c);
}
static inline int
mulib_binn_put_scalar (mulib_buffer_t *b, unsigned type, const void *data,
                       size_t n)
{
  unsigned char h[2];
  unsigned hn = 1;
  mulib_buffer_t tmp = { NULL, 0, 0 };
  if (type > UINT16_MAX || (type > 255 && !(type & 0x1000))
      || (type <= 255 && (type & 16)))
    return 0;
  if (type > 255)
    {
      h[0] = (unsigned char)(type >> 8);
      h[1] = (unsigned char)type;
      hn = 2;
    }
  else
    h[0] = (unsigned char)type;
  unsigned st = h[0] >> 5;
  if (st > 6)
    return 0;
  if (st < 5 && n != (st ? 1u << (st - 1) : 0u))
    return 0;
  int ok = mulib_buffer_append (&tmp, h, hn)
           && (st < 5 || mulib_binn_put_length_ (&tmp, n))
           && mulib_buffer_append (&tmp, data, n)
           && (st != 5 || mulib_buffer_append (&tmp, "", 1))
           && mulib_binn_validate (tmp.data, tmp.length)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_binn_put_container (mulib_buffer_t *b, unsigned type, uint32_t count,
                          const void *p, size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  size_t cw = count <= 127 ? 1 : 4;
  if (type < 0xe0 || type > 0xe2 || count > INT32_MAX
      || n > (size_t)INT32_MAX - 9)
    return 0;
  size_t total = n + 1 + 1 + cw;
  if (total > 127)
    total += 3;
  int ok = mulib_bin_put_uint (&tmp, type, 1, 0)
           && mulib_binn_put_length_ (&tmp, total)
           && mulib_binn_put_length_ (&tmp, count)
           && mulib_buffer_append (&tmp, p, n)
           && mulib_binn_validate (tmp.data, tmp.length)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
