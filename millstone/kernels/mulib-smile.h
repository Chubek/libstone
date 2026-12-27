/** @file mulib-smile.h
 * @brief Smile 1.0 non-sharing profile, native integer/float bits, UTF-8
 * text, raw binary, nested arrays and objects. Shared strings/names,
 * 7-bit binary and arbitrary precision numbers are not supported here.
 */
#ifndef MULIB_SMILE_H
#define MULIB_SMILE_H
#include "mulib-binary-item.h"
static inline int
mulib_smile_vint_ (mulib_bin_cursor *c, uint64_t *out)
{
  uint64_t v = 0;
  for (unsigned j = 0; j < 10; ++j)
    {
      unsigned x;
      if (!mulib_bin_octet (c, &x))
        return 0;
      if (x & 128)
        {
          if (x & 64 || v > UINT64_MAX >> 6)
            return 0;
          *out = (v << 6) | (x & 63);
          return 1;
        }
      if (v > UINT64_MAX >> 7)
        return 0;
      v = (v << 7) | x;
    }
  return 0;
}
static inline int
mulib_smile_put_vint_ (mulib_buffer_t *b, uint64_t v)
{
  unsigned char h[10];
  unsigned n = 1;
  h[9] = (unsigned char)(0x80 | (v & 63));
  v >>= 6;
  while (v)
    {
      h[9 - n] = (unsigned char)(v & 127);
      ++n;
      v >>= 7;
    }
  return mulib_buffer_append (b, h + 10 - n, n);
}
static inline int
mulib_smile_text_ (mulib_bin_cursor *c, unsigned t, int key,
                   mulib_bin_slice *s)
{
  size_t n;
  int ascii = 0;
  if (t == 0x20)
    n = 0;
  else if (!key && t >= 0x40 && t <= 0x7f)
    {
      n = t - 0x40 + 1;
      ascii = 1;
    }
  else if (!key && t >= 0x80 && t <= 0xbe)
    n = t - 0x80 + 2;
  else if (key && t >= 0x80 && t <= 0xbf)
    {
      n = t - 0x80 + 1;
      ascii = 1;
    }
  else if (key && t >= 0xc0 && t <= 0xf7)
    n = t - 0xc0 + 2;
  else if ((key && t == 0x34) || (!key && (t == 0xe0 || t == 0xe4)))
    {
      const unsigned char *p = c->input.data + c->offset,
                          *z = (const unsigned char *)memchr (
                              p, 0xfc, mulib_bin_remaining (c));
      if (!z)
        return 0;
      n = (size_t)(z - p);
      ascii = !key && t == 0xe0;
      if (!mulib_bin_take (c, n, s))
        return 0;
      ++c->offset;
      goto validate;
    }
  else
    return 0;
  if (!mulib_bin_take (c, n, s))
    return 0;
validate:
  if (ascii)
    {
      for (size_t j = 0; j < s->length; ++j)
        if (s->data[j] & 128)
          return 0;
    }
  return mulib_utf8_validate (s->data, s->length);
}
static inline int
mulib_smile_key (mulib_bin_cursor *c, mulib_bin_slice *s)
{
  if (!c || !s)
    return 0;
  mulib_bin_cursor p = *c;
  mulib_bin_slice x;
  unsigned t;
  if (!mulib_bin_octet (&p, &t) || !mulib_smile_text_ (&p, t, 1, &x))
    return 0;
  *c = p;
  *s = x;
  return 1;
}
static inline int
mulib_smile_scan_ (mulib_bin_cursor *c, mulib_bin_item *o, unsigned depth,
                   int raw)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  size_t start = c->offset, body;
  unsigned t, x;
  uint64_t v;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &t))
    return 0;
  if (t == 0x21)
    i.kind = MULIB_BIN_NULL;
  else if (t == 0x22 || t == 0x23)
    {
      i.kind = MULIB_BIN_BOOL;
      i.number = t - 0x22;
    }
  else if (t == 0x24 || t == 0x25 || (t >= 0xc0 && t <= 0xdf))
    {
      if (t >= 0xc0)
        v = t - 0xc0;
      else if (!mulib_smile_vint_ (c, &v) || (t == 0x24 && v > UINT32_MAX))
        return 0;
      i.kind = (v & 1) ? MULIB_BIN_NINT : MULIB_BIN_UINT;
      i.number = (v >> 1) ^ (UINT64_C (0) - (v & 1));
    }
  else if (t == 0x28 || t == 0x29)
    {
      i.kind = MULIB_BIN_FLOAT;
      i.tag = t == 0x28 ? 32 : 64;
      unsigned n = t == 0x28 ? 5 : 10, first = t == 0x28 ? 15 : 1;
      for (unsigned j = 0; j < n; ++j)
        {
          if (!mulib_bin_octet (c, &x) || x > 127 || (!j && x > first))
            return 0;
          i.number = (i.number << 7) | x;
        }
    }
  else if (t == 0xfd)
    {
      i.kind = MULIB_BIN_BYTES;
      if (!raw || !mulib_smile_vint_ (c, &v) || v > INT32_MAX
          || !mulib_bin_take (c, v, &i.payload))
        return 0;
      i.number = v;
    }
  else if (t == 0xf8 || t == 0xfa)
    {
      unsigned end = t == 0xf8 ? 0xf9 : 0xfb;
      mulib_bin_item child;
      mulib_bin_slice key;
      i.kind = t == 0xf8 ? MULIB_BIN_ARRAY : MULIB_BIN_MAP;
      body = c->offset;
      while (mulib_bin_remaining (c) && c->input.data[c->offset] != end)
        {
          if (t == 0xfa && !mulib_smile_key (c, &key))
            return 0;
          if (!mulib_smile_scan_ (c, &child, depth + 1, raw))
            return 0;
          ++i.number;
        }
      if (!mulib_bin_remaining (c))
        return 0;
      i.payload.data = c->input.data + body;
      i.payload.length = c->offset - body;
      ++c->offset;
    }
  else
    {
      i.kind = MULIB_BIN_TEXT;
      if (!mulib_smile_text_ (c, t, 0, &i.payload))
        return 0;
      i.number = i.payload.length;
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *o = i;
  return 1;
}
static inline int
mulib_smile_next (mulib_bin_cursor *c, mulib_bin_item *i, int raw)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_smile_scan_ (&p, i, 0, raw))
    return 0;
  *c = p;
  return 1;
}
/* Parse a complete one-root document. A header may advertise sharing, but
 * this profile rejects actual shared-reference tokens rather than guessing.
 */
static inline int
mulib_smile_document (const void *p, size_t n, mulib_bin_item *i)
{
  if (!p || !i)
    return 0;
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  int raw = 0;
  mulib_bin_item x;
  if (n >= 4 && !memcmp (p, ":)\n", 3))
    {
      unsigned flags = c.input.data[3];
      if (flags & 0xf8)
        return 0;
      raw = (flags & 4) != 0;
      c.offset = 4;
    }
  if (!mulib_smile_next (&c, &x, raw))
    return 0;
  if (mulib_bin_remaining (&c) == 1 && c.input.data[c.offset] == 0xff)
    ++c.offset;
  if (!mulib_bin_exact (c))
    return 0;
  *i = x;
  return 1;
}
static inline int
mulib_smile_put_header (mulib_buffer_t *b, int raw)
{
  unsigned char h[4] = { 0x3a, 0x29, 0x0a, (unsigned char)(raw ? 4 : 0) };
  return mulib_buffer_append (b, h, 4);
}
static inline int
mulib_smile_put_int (mulib_buffer_t *b, int64_t x)
{
  uint64_t v = x < 0 ? 2 * (uint64_t)(-(x + 1)) + 1 : 2 * (uint64_t)x;
  if (v < 32)
    return mulib_bin_put_uint (b, 0xc0 | v, 1, 0);
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = mulib_bin_put_uint (&tmp, v <= UINT32_MAX ? 0x24 : 0x25, 1, 0)
           && mulib_smile_put_vint_ (&tmp, v)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_smile_put_float (mulib_buffer_t *b, unsigned width, uint64_t bits)
{
  unsigned char h[11];
  unsigned n = width == 32 ? 5 : 10;
  if ((width != 32 && width != 64) || (width == 32 && bits > UINT32_MAX))
    return 0;
  h[0] = (unsigned char)(width == 32 ? 0x28 : 0x29);
  for (unsigned j = 0; j < n; ++j)
    {
      h[n - j] = (unsigned char)(bits & 127);
      bits >>= 7;
    }
  return mulib_buffer_append (b, h, n + 1);
}
static inline int
mulib_smile_put_text (mulib_buffer_t *b, int key, const void *p, size_t n)
{
  int ascii = 1;
  unsigned char h;
  if ((!p && n) || !mulib_utf8_validate ((const unsigned char *)p, n))
    return 0;
  for (size_t j = 0; j < n; ++j)
    if (((const unsigned char *)p)[j] & 128)
      {
        ascii = 0;
        break;
      }
  if (!n)
    h = 0x20;
  else if (ascii && n <= 64)
    h = (unsigned char)((key ? 0x80 : 0x40) + n - 1);
  else if (!ascii && n <= (key ? 57u : 64u))
    h = (unsigned char)((key ? 0xc0 : 0x80) + n - 2);
  else
    {
      h = (unsigned char)(key ? 0x34 : ascii ? 0xe0 : 0xe4);
      mulib_buffer_t tmp = { NULL, 0, 0 };
      int ok = mulib_buffer_append (&tmp, &h, 1)
               && mulib_buffer_append (&tmp, p, n)
               && mulib_bin_put_uint (&tmp, 0xfc, 1, 0)
               && mulib_buffer_append (b, tmp.data, tmp.length);
      mulib_buffer_free (&tmp);
      return ok;
    }
  return mulib_bin_join (b, &h, 1, p, n);
}
static inline int
mulib_smile_put_binary (mulib_buffer_t *b, const void *p, size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = n <= INT32_MAX && mulib_bin_put_uint (&tmp, 0xfd, 1, 0)
           && mulib_smile_put_vint_ (&tmp, n)
           && mulib_bin_join (b, tmp.data, tmp.length, p, n);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
