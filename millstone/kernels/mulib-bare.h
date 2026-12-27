/** @file mulib-bare.h
 * @brief BARE schema-directed scalar/wire primitives (draft-devault-bare-15).
 * Compose records, optional/union tags and counted collections by reading
 * their schema-specified fields; no schema inference from byte streams.
 */
#ifndef MULIB_BARE_H
#define MULIB_BARE_H
#include "mulib-binary-item.h"
static inline int
mulib_bare_get_uint (mulib_bin_cursor *c, uint64_t *v)
{
  if (!c || !v)
    return 0;
  mulib_bin_cursor p = *c;
  uint64_t x = 0;
  for (unsigned i = 0; i < 10; ++i)
    {
      unsigned b;
      if (!mulib_bin_octet (&p, &b) || (i == 9 && b > 1))
        return 0;
      x |= (uint64_t)(b & 127) << (7 * i);
      if (!(b & 128))
        {
          if (i && b == 0)
            return 0;
          *v = x;
          *c = p;
          return 1;
        }
    }
  return 0;
}
static inline int
mulib_bare_put_uint (mulib_buffer_t *b, uint64_t x)
{
  unsigned char out[10];
  unsigned n = 0;
  do
    {
      out[n++] = (unsigned char)((x & 127) | (x >= 128 ? 128 : 0));
      x >>= 7;
    }
  while (x);
  return mulib_buffer_append (b, out, n);
}
static inline int
mulib_bare_get_int (mulib_bin_cursor *c, int64_t *v)
{
  uint64_t x;
  if (!v || !mulib_bare_get_uint (c, &x))
    return 0;
  *v = (x & 1) ? -1 - (int64_t)(x >> 1) : (int64_t)(x >> 1);
  return 1;
}
static inline int
mulib_bare_put_int (mulib_buffer_t *b, int64_t x)
{
  uint64_t v = x < 0 ? ((uint64_t)(-(x + 1)) * 2 + 1) : (uint64_t)x * 2;
  return mulib_bare_put_uint (b, v);
}
static inline int
mulib_bare_get_fixed (mulib_bin_cursor *c, unsigned n, uint64_t *bits)
{
  return (n == 1 || n == 2 || n == 4 || n == 8)
         && mulib_bin_uint (c, n, 1, bits);
}
static inline int
mulib_bare_put_fixed (mulib_buffer_t *b, unsigned n, uint64_t bits)
{
  return (n == 1 || n == 2 || n == 4 || n == 8)
         && (n == 8 || bits < (UINT64_C (1) << (n * 8)))
         && mulib_bin_put_uint (b, bits, n, 1);
}
static inline int
mulib_bare_get_bool (mulib_bin_cursor *c, int *v)
{
  if (!c || !v)
    return 0;
  mulib_bin_cursor p = *c;
  unsigned x;
  if (!mulib_bin_octet (&p, &x) || x > 1)
    return 0;
  *v = (int)x;
  *c = p;
  return 1;
}
static inline int
mulib_bare_put_bool (mulib_buffer_t *b, int v)
{
  return (v == 0 || v == 1) && mulib_bin_put_uint (b, (unsigned)v, 1, 1);
}
static inline int
mulib_bare_get_bytes (mulib_bin_cursor *c, int text, size_t limit,
                      mulib_bin_slice *s)
{
  if (!c || !s)
    return 0;
  mulib_bin_cursor p = *c;
  uint64_t n;
  mulib_bin_slice x;
  if (!mulib_bare_get_uint (&p, &n) || n > limit || !mulib_bin_take (&p, n, &x)
      || (text && !mulib_utf8_validate (x.data, x.length)))
    return 0;
  *s = x;
  *c = p;
  return 1;
}
static inline int
mulib_bare_put_bytes (mulib_buffer_t *b, int text, const void *p, size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok;
  if ((!p && n)
      || (text && !mulib_utf8_validate ((const unsigned char *)p, n)))
    return 0;
  ok = mulib_bare_put_uint (&tmp, n)
       && mulib_bin_join (b, tmp.data, tmp.length, p, n);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
