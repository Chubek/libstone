/** @file mulib-rlp.h
 * @brief Ethereum recursive length prefix (RLP), canonical byte strings and
 * lists. Application-level integers are not inferred from byte strings.
 */
#ifndef MULIB_RLP_H
#define MULIB_RLP_H
#include "mulib-binary-item.h"
static inline int
mulib_rlp_scan_ (mulib_bin_cursor *c, mulib_bin_item *o, unsigned depth)
{
  unsigned x, w;
  uint64_t n;
  size_t start = c->offset;
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &x))
    return 0;
  if (x < 0x80)
    {
      i.kind = MULIB_BIN_BYTES;
      i.payload.data = c->input.data + start;
      i.payload.length = 1;
      i.number = 1;
    }
  else
    {
      i.kind = x < 0xc0 ? MULIB_BIN_BYTES : MULIB_BIN_ARRAY;
      unsigned base = x < 0xc0 ? 0x80 : 0xc0;
      if (x - base < 56)
        n = x - base;
      else
        {
          w = x - base - 55;
          if (!mulib_bin_remaining (c) || !c->input.data[c->offset]
              || !mulib_bin_uint (c, w, 0, &n) || n < 56)
            return 0;
        }
      if (!mulib_bin_take (c, n, &i.payload))
        return 0;
      if (i.kind == MULIB_BIN_BYTES)
        {
          if (n == 1 && i.payload.data[0] < 0x80)
            return 0;
          i.number = n;
        }
      else
        {
          mulib_bin_cursor child
              = mulib_bin_cursor_make (i.payload.data, i.payload.length);
          mulib_bin_item ci;
          while (mulib_bin_remaining (&child))
            {
              if (!mulib_rlp_scan_ (&child, &ci, depth + 1))
                return 0;
              ++i.number;
            }
        }
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *o = i;
  return 1;
}
static inline int
mulib_rlp_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_rlp_scan_ (&p, i, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_rlp_validate (const void *p, size_t n)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  mulib_bin_item i;
  return mulib_rlp_next (&c, &i) && mulib_bin_exact (c);
}
static inline int
mulib_rlp_put (mulib_buffer_t *b, int list, const void *data, size_t n)
{
  const unsigned char *p = (const unsigned char *)data;
  unsigned char h[9];
  unsigned hn = 1, base = list ? 0xc0 : 0x80;
  if (!p && n)
    return 0;
  if (list)
    {
      mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
      mulib_bin_item i;
      while (mulib_bin_remaining (&c))
        if (!mulib_rlp_scan_ (&c, &i, 1))
          return 0;
    }
  else if (n == 1 && p[0] < 0x80)
    return mulib_buffer_append (b, p, 1);
  if (n < 56)
    h[0] = (unsigned char)(base + n);
  else
    {
      uint64_t v = n;
      unsigned w = 0;
      while (v)
        {
          ++w;
          v >>= 8;
        }
      hn = w + 1;
      h[0] = (unsigned char)(base + 55 + w);
      for (unsigned j = 0; j < w; ++j)
        h[j + 1] = (unsigned char)((uint64_t)n >> (8 * (w - 1 - j)));
    }
  return mulib_bin_join (b, h, hn, p, n);
}
static inline int
mulib_rlp_put_uint (mulib_buffer_t *b, uint64_t v)
{
  unsigned char h[8];
  unsigned n = 0;
  while (v)
    {
      h[7 - n] = (unsigned char)v;
      ++n;
      v >>= 8;
    }
  return mulib_rlp_put (b, 0, h + 8 - n, n);
}
#endif
