/** @file mulib-bencode.h
 * @brief Canonical BitTorrent Bencode reader and composable wire writer.
 * Integers are held as their arbitrary precision decimal digit slice.
 * Dictionary keys must be byte strings in unsigned lexicographic order.
 */
#ifndef MULIB_BENCODE_H
#define MULIB_BENCODE_H
#include "mulib-binary-item.h"
static inline int
mulib_bencode_digits_ (mulib_bin_cursor *c, unsigned end, uint64_t *value,
                       int arbitrary)
{
  uint64_t v = 0;
  size_t start = c->offset;
  while (mulib_bin_remaining (c))
    {
      unsigned b = c->input.data[c->offset];
      if (b == end)
        break;
      if (b < '0' || b > '9')
        return 0;
      if (c->offset > start && c->input.data[start] == '0')
        return 0;
      if (v > (UINT64_MAX - (b - '0')) / 10)
        {
          if (!arbitrary)
            return 0;
        }
      else
        v = v * 10 + b - '0';
      ++c->offset;
    }
  if (!mulib_bin_remaining (c) || c->offset == start)
    return 0;
  ++c->offset;
  *value = v;
  return 1;
}
static inline int
mulib_bencode_scan_ (mulib_bin_cursor *c, mulib_bin_item *o, unsigned depth)
{
  mulib_bin_item i;
  memset (&i, 0, sizeof i);
  size_t start = c->offset, body;
  unsigned x;
  uint64_t n;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &x))
    return 0;
  if (x == 'i')
    {
      body = c->offset;
      i.kind = MULIB_BIN_UINT;
      if (mulib_bin_remaining (c) && c->input.data[c->offset] == '-')
        {
          ++c->offset;
          i.kind = MULIB_BIN_NINT;
          if (mulib_bin_remaining (c) && c->input.data[c->offset] == '0')
            return 0;
        }
      if (!mulib_bencode_digits_ (c, 'e', &n, 1))
        return 0;
      i.payload.data = c->input.data + body;
      i.payload.length = c->offset - body - 1;
    }
  else if (x == 'l' || x == 'd')
    {
      mulib_bin_slice prev = { NULL, 0 };
      mulib_bin_item child;
      i.kind = x == 'l' ? MULIB_BIN_ARRAY : MULIB_BIN_MAP;
      body = c->offset;
      while (mulib_bin_remaining (c) && c->input.data[c->offset] != 'e')
        {
          if (!mulib_bencode_scan_ (c, &child, depth + 1))
            return 0;
          if (x == 'd')
            {
              if (child.kind != MULIB_BIN_BYTES
                  || (prev.data
                      && mulib_bin_compare (prev, child.payload) >= 0))
                return 0;
              prev = child.payload;
              if (!mulib_bencode_scan_ (c, &child, depth + 1))
                return 0;
            }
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
      --c->offset;
      i.kind = MULIB_BIN_BYTES;
      if (!mulib_bencode_digits_ (c, ':', &n, 0)
          || !mulib_bin_take (c, n, &i.payload))
        return 0;
      i.number = n;
    }
  i.encoded.data = c->input.data + start;
  i.encoded.length = c->offset - start;
  *o = i;
  return 1;
}
static inline int
mulib_bencode_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_bencode_scan_ (&p, i, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_bencode_validate (const void *p, size_t n)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  mulib_bin_item i;
  return mulib_bencode_next (&c, &i) && mulib_bin_exact (c);
}
static inline int
mulib_bencode_put_bytes (mulib_buffer_t *b, const void *p, size_t n)
{
  char h[32];
  int hlen = snprintf (h, sizeof h, "%zu:", n);
  return hlen > 0 && (size_t)hlen < sizeof h
         && mulib_bin_join (b, h, (size_t)hlen, p, n);
}
static inline int
mulib_bencode_put_integer (mulib_buffer_t *b, const char *s, size_t n)
{
  if (!s || !n)
    return 0;
  size_t j = s[0] == '-' ? 1 : 0;
  if (j == n || (s[j] == '0' && (n - j > 1 || j)))
    return 0;
  for (; j < n; ++j)
    if (s[j] < '0' || s[j] > '9')
      return 0;
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = mulib_buffer_append (&tmp, "i", 1)
           && mulib_buffer_append (&tmp, s, n)
           && mulib_buffer_append (&tmp, "e", 1)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_bencode_put_container (mulib_buffer_t *b, int dict, const void *data,
                             size_t n)
{
  unsigned char start = (unsigned char)(dict ? 'd' : 'l');
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = mulib_buffer_append (&tmp, &start, 1)
           && mulib_buffer_append (&tmp, data, n)
           && mulib_buffer_append (&tmp, "e", 1)
           && mulib_bencode_validate (tmp.data, tmp.length)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
