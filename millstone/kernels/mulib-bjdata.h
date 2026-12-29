/** @file mulib-bjdata.h
 * @brief Binary JData little-endian flat values and optimized 1-D containers.
 * Uses UBJSON grammar with BJData unsigned/half/byte extensions. ND arrays
 * and columnar table extensions are deliberately rejected by this profile.
 */
#ifndef MULIB_BJDATA_H
#define MULIB_BJDATA_H
#include "mulib-ubjson.h"
static inline int
mulib_bjdata_next (mulib_bin_cursor *c, mulib_bin_item *i)
{
  if (!c || !i)
    return 0;
  mulib_bin_cursor p = *c;
  if (!mulib_ubjson_scan_ (&p, i, 0, 1, 0))
    return 0;
  *c = p;
  return 1;
}
static inline int
mulib_bjdata_validate (const void *p, size_t n)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  mulib_bin_item i;
  if (!mulib_bjdata_next (&c, &i))
    return 0;
  while (mulib_bin_remaining (&c) && c.input.data[c.offset] == 'N')
    ++c.offset;
  return mulib_bin_exact (c);
}
static inline int
mulib_bjdata_put_bits (mulib_buffer_t *b, unsigned marker, uint64_t bits)
{
  return mulib_ubjson_put_bits_ (b, marker, 1, bits);
}
static inline int
mulib_bjdata_put_int (mulib_buffer_t *b, int64_t v)
{
  return mulib_ubjson_put_int_ (b, 1, v);
}
static inline int
mulib_bjdata_put_text (mulib_buffer_t *b, int key, const void *p, size_t n)
{
  return mulib_ubjson_put_text_ (b, 1, key, p, n);
}
static inline int
mulib_bjdata_put_number (mulib_buffer_t *b, const char *p, size_t n)
{
  return mulib_ubjson_put_number_ (b, 1, p, n);
}
static inline int
mulib_bjdata_put_container (mulib_buffer_t *b, int object, unsigned type,
                            uint64_t count, const void *p, size_t n)
{
  return mulib_ubjson_put_container_ (b, 1, object, type, count, p, n);
}
#endif
