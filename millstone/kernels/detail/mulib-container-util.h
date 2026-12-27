/** @file mulib-container-util.h
 * Internal checked byte-cursor and arithmetic helpers for container codecs.
 * Not a format API. */
#ifndef MULIB_CONTAINER_UTIL_H
#define MULIB_CONTAINER_UTIL_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <limits.h>
typedef struct mulib_ct_cursor_
{
  const unsigned char *p;
  size_t n, pos;
} mulib_ct_cursor_;
static inline int
mulib_ct_mul_ (size_t a, size_t b, size_t *out)
{
  if (a && b > SIZE_MAX / a)
    return 0;
  *out = a * b;
  return 1;
}
static inline int
mulib_ct_add_ (size_t a, size_t b, size_t *out)
{
  if (b > SIZE_MAX - a)
    return 0;
  *out = a + b;
  return 1;
}
static inline uint64_t
mulib_ct_load_ (const unsigned char *p, unsigned w, int be)
{
  uint64_t result = 0;
  for (unsigned i = 0; i < w; ++i)
    result |= (uint64_t)p[be ? w - i - 1 : i] << (8 * i);
  return result;
}
static inline void
mulib_ct_store_ (unsigned char *p, unsigned w, uint64_t v, int be)
{
  for (unsigned i = 0; i < w; ++i)
    p[be ? w - i - 1 : i] = (unsigned char)(v >> (8 * i));
}
static inline int
mulib_ct_take_ (mulib_ct_cursor_ *c, size_t n, const unsigned char **p)
{
  if (!c || !c->p || c->pos > c->n || n > c->n - c->pos)
    return 0;
  if (p) *p = c->p + c->pos;
  c->pos += n;
  return 1;
}
static inline int
mulib_ct_uint_ (mulib_ct_cursor_ *c, unsigned w, int be, uint64_t *v)
{
  const unsigned char *p;
  if (w == 0 || w > 8 || !mulib_ct_take_ (c, w, &p))
    return 0;
  *v = mulib_ct_load_ (p, w, be);
  return 1;
}
/* Parse a decimal unsigned integer, with exact overflow checking. */
static inline int
mulib_ct_dec_ (const unsigned char *p, size_t n, size_t *out)
{
  size_t x = 0;
  if (!p || !n)
    return 0;
  for (size_t i = 0; i < n; ++i)
    {
      unsigned d = p[i] - (unsigned)'0';
      if (d > 9 || x > (SIZE_MAX - d) / 10)
        return 0;
      x = x * 10 + d;
    }
  *out = x;
  return 1;
}
#endif
