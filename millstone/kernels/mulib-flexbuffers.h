/** @file mulib-flexbuffers.h
 * @brief FlexBuffers root/reference views with checked offsets, maps,
 * vectors, scalar and indirect scalar reads, text and blobs. Scalar and
 * homogeneous uint vector builders. Legacy typed string vector rejected.
 */
#ifndef MULIB_FLEXBUFFERS_H
#define MULIB_FLEXBUFFERS_H
#include "mulib-binary-item.h"
typedef struct
{
  mulib_bin_slice input;
  size_t slot;
  unsigned parent_width, width, type;
} mulib_flexbuffers_ref;
enum
{
  MULIB_FLEX_NULL = 0,
  MULIB_FLEX_INT = 1,
  MULIB_FLEX_UINT = 2,
  MULIB_FLEX_FLOAT = 3,
  MULIB_FLEX_KEY = 4,
  MULIB_FLEX_STRING = 5,
  MULIB_FLEX_INDIRECT_INT = 6,
  MULIB_FLEX_INDIRECT_UINT = 7,
  MULIB_FLEX_INDIRECT_FLOAT = 8,
  MULIB_FLEX_MAP = 9,
  MULIB_FLEX_VECTOR = 10,
  MULIB_FLEX_VECTOR_INT = 11,
  MULIB_FLEX_VECTOR_UINT = 12,
  MULIB_FLEX_VECTOR_FLOAT = 13,
  MULIB_FLEX_VECTOR_KEY = 14,
  MULIB_FLEX_BLOB = 25,
  MULIB_FLEX_BOOL = 26,
  MULIB_FLEX_VECTOR_BOOL = 36
};
static inline int
mulib_flexbuffers_width_ (uint64_t w)
{
  return w == 1 || w == 2 || w == 4 || w == 8;
}
static inline int
mulib_flexbuffers_load_ (mulib_bin_slice s, size_t o, unsigned w, uint64_t *v)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (s.data, s.length);
  c.offset = o;
  return mulib_flexbuffers_width_ (w) && mulib_bin_uint (&c, w, 1, v);
}
static inline int
mulib_flexbuffers_target_ (mulib_flexbuffers_ref r, size_t *o)
{
  uint64_t delta;
  if (!o || !mulib_flexbuffers_load_ (r.input, r.slot, r.parent_width, &delta)
      || delta > r.slot || !mulib_flexbuffers_width_ (r.width))
    return 0;
  *o = r.slot - (size_t)delta;
  return (*o & (r.width - 1)) == 0;
}
static inline int
mulib_flexbuffers_root (const void *p, size_t n, mulib_flexbuffers_ref *out)
{
  if (!p || n < 3 || !out)
    return 0;
  const unsigned char *s = (const unsigned char *)p;
  unsigned w = s[n - 1], packed = s[n - 2];
  if (!mulib_flexbuffers_width_ (w) || n - 2 < w)
    return 0;
  mulib_flexbuffers_ref r
      = { { s, n - 2 }, n - 2 - w, w, 1u << (packed & 3), packed >> 2 };
  *out = r;
  return 1;
}
static inline int
mulib_flexbuffers_scalar (mulib_flexbuffers_ref r, mulib_bin_item *o)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  size_t pos = r.slot;
  unsigned w = r.parent_width, t = r.type;
  if (!o)
    return 0;
  if (t >= 6 && t <= 8)
    {
      if (!mulib_flexbuffers_target_ (r, &pos) || r.slot - pos < r.width)
        return 0;
      w = r.width;
      t -= 5;
    }
  if (t <= 3 || t == 26)
    {
      if (!mulib_flexbuffers_load_ (r.input, pos, w, &i.number))
        return 0;
      if (t == 0)
        {
          if (i.number)
            return 0;
          i.kind = MULIB_BIN_NULL;
        }
      else if (t == 1)
        {
          i.number = mulib_bin_twos (i.number, w);
          i.kind = i.number >> 63 ? MULIB_BIN_NINT : MULIB_BIN_UINT;
        }
      else if (t == 2)
        i.kind = MULIB_BIN_UINT;
      else if (t == 3)
        {
          if (w != 4 && w != 8)
            return 0;
          i.kind = MULIB_BIN_FLOAT;
          i.tag = w * 8;
        }
      else
        {
          if (i.number > 1)
            return 0;
          i.kind = MULIB_BIN_BOOL;
        }
    }
  else if (t == 4 || t == 5 || t == 25)
    {
      uint64_t n;
      size_t limit;
      if (!mulib_flexbuffers_target_ (r, &pos))
        return 0;
      limit = r.slot - pos;
      if (t == 4)
        {
          const unsigned char *z
              = (const unsigned char *)memchr (r.input.data + pos, 0, limit);
          if (!z)
            return 0;
          n = (uint64_t)(z - (r.input.data + pos));
        }
      else
        {
          if (pos < r.width
              || !mulib_flexbuffers_load_ (r.input, pos - r.width, r.width, &n)
              || n > limit)
            return 0;
          if (t == 5 && (n == limit || r.input.data[pos + (size_t)n]))
            return 0;
        }
      i.payload.data = r.input.data + pos;
      i.payload.length = (size_t)n;
      i.number = n;
      if (t == 25)
        i.kind = MULIB_BIN_BYTES;
      else
        {
          i.kind = MULIB_BIN_TEXT;
          if (!mulib_utf8_validate (i.payload.data, i.payload.length))
            return 0;
        }
    }
  else
    return 0;
  *o = i;
  return 1;
}
static inline int
mulib_flexbuffers_vector_ (mulib_flexbuffers_ref r, size_t *pos, size_t *count,
                           unsigned *type)
{
  uint64_t n;
  unsigned t = r.type;
  if (t != 9 && t != 10 && (t < 11 || t > 14) && (t < 16 || t > 24) && t != 36)
    return 0;
  if (!mulib_flexbuffers_target_ (r, pos))
    return 0;
  if (t >= 16 && t <= 24)
    {
      n = (t - 16) / 3 + 2;
      *type = (t - 16) % 3 + 1;
    }
  else
    {
      if (*pos < r.width
          || !mulib_flexbuffers_load_ (r.input, *pos - r.width, r.width, &n))
        return 0;
      *type = t == 9 || t == 10 ? 0 : t == 36 ? 26 : t - 10;
    }
  size_t width = r.width + (*type == 0 ? 1u : 0u);
  if (n > (r.slot - *pos) / width)
    return 0;
  *count = (size_t)n;
  return 1;
}
static inline int
mulib_flexbuffers_count (mulib_flexbuffers_ref r, size_t *count)
{
  size_t pos;
  unsigned type;
  return count && mulib_flexbuffers_vector_ (r, &pos, count, &type);
}
static inline int
mulib_flexbuffers_child (mulib_flexbuffers_ref r, size_t index,
                         mulib_flexbuffers_ref *out)
{
  unsigned t, w = r.width;
  size_t pos, count;
  if (!out || !mulib_flexbuffers_vector_ (r, &pos, &count, &t)
      || index >= count)
    return 0;
  unsigned packed = t ? (t << 2) : r.input.data[pos + count * w + index];
  mulib_flexbuffers_ref child = { r.input, pos + index * w, w,
                                  t == 4 ? 1
                                  : t    ? w
                                         : 1u << (packed & 3),
                                  packed >> 2 };
  *out = child;
  return 1;
}
static inline int
mulib_flexbuffers_map_key (mulib_flexbuffers_ref r, size_t index,
                           mulib_bin_slice *out)
{
  size_t pos, count;
  unsigned t;
  uint64_t kw;
  mulib_flexbuffers_ref keys, child;
  mulib_bin_item i;
  if (!out || r.type != 9 || !mulib_flexbuffers_vector_ (r, &pos, &count, &t)
      || pos < 3 * r.width || index >= count
      || !mulib_flexbuffers_load_ (r.input, pos - 2 * r.width, r.width, &kw)
      || !mulib_flexbuffers_width_ (kw))
    return 0;
  keys.input = r.input;
  keys.slot = pos - 3 * r.width;
  keys.parent_width = r.width;
  keys.width = (unsigned)kw;
  keys.type = 14;
  size_t kc;
  if (!mulib_flexbuffers_count (keys, &kc) || kc != count
      || !mulib_flexbuffers_child (keys, index, &child)
      || !mulib_flexbuffers_scalar (child, &i))
    return 0;
  *out = i.payload;
  return 1;
}
static inline int
mulib_flexbuffers_verify_ (mulib_flexbuffers_ref r, unsigned depth,
                           size_t *budget)
{
  mulib_bin_item i;
  size_t n;
  mulib_bin_slice prev = { NULL, 0 };
  if (depth > MULIB_BIN_MAX_DEPTH || !*budget)
    return 0;
  --*budget;
  if (mulib_flexbuffers_scalar (r, &i))
    {
      if (i.payload.length > *budget)
        return 0;
      *budget -= i.payload.length;
      return 1;
    }
  if (!mulib_flexbuffers_count (r, &n))
    return 0;
  /* Empty maps still need a valid key vector and length, see map prefix. */
  if (r.type == 9)
    {
      size_t pos, kc;
      unsigned t;
      uint64_t kw;
      mulib_flexbuffers_ref keys;
      if (!mulib_flexbuffers_vector_ (r, &pos, &n, &t) || pos < 3 * r.width
          || !mulib_flexbuffers_load_ (r.input, pos - 2 * r.width, r.width,
                                       &kw)
          || !mulib_flexbuffers_width_ (kw))
        return 0;
      keys.input = r.input;
      keys.slot = pos - 3 * r.width;
      keys.parent_width = r.width;
      keys.width = (unsigned)kw;
      keys.type = 14;
      if (!mulib_flexbuffers_count (keys, &kc) || kc != n)
        return 0;
    }
  for (size_t j = 0; j < n; ++j)
    {
      if (r.type == 9)
        {
          mulib_bin_slice key;
          if (!mulib_flexbuffers_map_key (r, j, &key)
              || (prev.data && mulib_bin_compare (prev, key) >= 0))
            return 0;
          if (key.length > *budget)
            return 0;
          *budget -= key.length;
          prev = key;
        }
      mulib_flexbuffers_ref child;
      if (!mulib_flexbuffers_child (r, j, &child)
          || !mulib_flexbuffers_verify_ (child, depth + 1, budget))
        return 0;
    }
  return 1;
}
static inline int
mulib_flexbuffers_validate (const void *p, size_t n)
{
  mulib_flexbuffers_ref r;
  size_t budget = n > SIZE_MAX / 8 ? SIZE_MAX : n * 8;
  return mulib_flexbuffers_root (p, n, &r)
         && mulib_flexbuffers_verify_ (r, 0, &budget);
}
static inline unsigned
mulib_flexbuffers_bitwidth_ (unsigned w)
{
  return w == 1 ? 0 : w == 2 ? 1 : w == 4 ? 2 : 3;
}
static inline unsigned
mulib_flexbuffers_minwidth_ (uint64_t v)
{
  return v <= UINT8_MAX ? 1 : v <= UINT16_MAX ? 2 : v <= UINT32_MAX ? 4 : 8;
}
static inline int
mulib_flexbuffers_finish_ (mulib_buffer_t *b, unsigned type, unsigned childw,
                           unsigned rootw, uint64_t value)
{
  return mulib_bin_put_uint (b, value, rootw, 1)
         && mulib_bin_put_uint (
             b, (type << 2) | mulib_flexbuffers_bitwidth_ (childw), 1, 0)
         && mulib_bin_put_uint (b, rootw, 1, 0);
}
static inline int
mulib_flexbuffers_put_scalar (mulib_buffer_t *b, unsigned type, unsigned width,
                              uint64_t bits)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  if (!mulib_flexbuffers_width_ (width)
      || (width < 8 && bits >= (UINT64_C (1) << (width * 8)))
      || (type > 3 && type != 26))
    return 0;
  int ok = mulib_flexbuffers_finish_ (&tmp, type, width, width, bits)
           && mulib_flexbuffers_validate (tmp.data, tmp.length)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_flexbuffers_put_bytes (mulib_buffer_t *b, int text, const void *p,
                             size_t n)
{
  if ((!p && n)
      || (text && !mulib_utf8_validate ((const unsigned char *)p, n)))
    return 0;
  mulib_buffer_t tmp = { NULL, 0, 0 };
  unsigned w = mulib_flexbuffers_minwidth_ (n);
  unsigned rw;
  size_t pad, target = w;
  int ok = mulib_bin_put_uint (&tmp, n, w, 1)
           && mulib_buffer_append (&tmp, p, n)
           && (!text || mulib_buffer_append (&tmp, "", 1));
  if (!ok || tmp.length > SIZE_MAX - 7)
    {
      mulib_buffer_free (&tmp);
      return 0;
    }
  rw = mulib_flexbuffers_minwidth_ (tmp.length - target + 7);
  pad = (rw - (tmp.length & (rw - 1))) & (rw - 1);
  unsigned char zero[8] = { 0 };
  ok = mulib_buffer_append (&tmp, zero, pad)
       && mulib_flexbuffers_finish_ (&tmp, text ? 5 : 25, w, rw,
                                     tmp.length - target)
       && mulib_flexbuffers_validate (tmp.data, tmp.length)
       && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_flexbuffers_put_uint_vector (mulib_buffer_t *b, const uint64_t *values,
                                   size_t n)
{
  if (!values && n)
    return 0;
  unsigned w = mulib_flexbuffers_minwidth_ (n);
  for (size_t j = 0; j < n; ++j)
    {
      unsigned x = mulib_flexbuffers_minwidth_ (values[j]);
      if (x > w)
        w = x;
    }
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = mulib_bin_put_uint (&tmp, n, w, 1);
  for (size_t j = 0; ok && j < n; ++j)
    ok = mulib_bin_put_uint (&tmp, values[j], w, 1);
  if (!ok || tmp.length > SIZE_MAX - 7)
    {
      mulib_buffer_free (&tmp);
      return 0;
    }
  unsigned rw = mulib_flexbuffers_minwidth_ (tmp.length - w + 7);
  size_t pad = (rw - (tmp.length & (rw - 1))) & (rw - 1);
  unsigned char zero[8] = { 0 };
  ok = mulib_buffer_append (&tmp, zero, pad)
       && mulib_flexbuffers_finish_ (&tmp, 12, w, rw, tmp.length - w)
       && mulib_flexbuffers_validate (tmp.data, tmp.length)
       && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
