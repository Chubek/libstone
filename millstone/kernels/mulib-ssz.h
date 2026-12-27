/** @file mulib-ssz.h
 * @brief Ethereum Simple Serialize primitive encoding, bitlists/bitvectors,
 * and schema-directed offset table validation for variable-sized children.
 * No hash-tree-root or Merkleization is implied by validation.
 */
#ifndef MULIB_SSZ_H
#define MULIB_SSZ_H
#include "mulib-binary-item.h"
static inline int
mulib_ssz_get_uint (mulib_bin_cursor *c, unsigned width, uint64_t *v)
{
  return (width == 1 || width == 2 || width == 4 || width == 8)
         && mulib_bin_uint (c, width, 1, v);
}
static inline int
mulib_ssz_put_uint (mulib_buffer_t *b, unsigned width, uint64_t v)
{
  return (width == 1 || width == 2 || width == 4 || width == 8)
         && (width == 8 || v < (UINT64_C (1) << (width * 8)))
         && mulib_bin_put_uint (b, v, width, 1);
}
static inline int
mulib_ssz_get_bool (mulib_bin_cursor *c, int *v)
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
mulib_ssz_put_bool (mulib_buffer_t *b, int v)
{
  return (v == 0 || v == 1) && mulib_bin_put_uint (b, (unsigned)v, 1, 1);
}
/* Bitvector values borrow bytes, and reject unused high bits. */
static inline int
mulib_ssz_bitvector (const void *p, size_t n, size_t bits)
{
  const unsigned char *s = (const unsigned char *)p;
  if ((!p && n) || n != bits / 8 + (bits % 8 != 0))
    return 0;
  return !n || !(bits % 8) || (s[n - 1] >> (bits % 8)) == 0;
}
/* A bitlist has a required final delimiter bit; return number of data bits. */
static inline int
mulib_ssz_bitlist (const void *p, size_t n, size_t limit, size_t *bits)
{
  const unsigned char *s = (const unsigned char *)p;
  unsigned j = 0, v;
  size_t len;
  if (!p || !n || !bits || !s[n - 1] || n - 1 > SIZE_MAX / 8)
    return 0;
  v = s[n - 1];
  while (v > 1)
    {
      ++j;
      v >>= 1;
    }
  len = 8 * (n - 1);
  if (j > SIZE_MAX - len || len + j > limit)
    return 0;
  *bits = len + j;
  return 1;
}
static inline int
mulib_ssz_put_bitlist (mulib_buffer_t *b, const void *p, size_t bits)
{
  const unsigned char *s = (const unsigned char *)p;
  size_t n = bits / 8;
  unsigned rem = (unsigned)(bits % 8);
  if (!mulib_ssz_bitvector (p, n + (rem != 0), bits))
    return 0;
  unsigned char last = (unsigned char)((rem ? s[n] : 0) | (1u << rem));
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = mulib_buffer_append (&tmp, p, n)
           && mulib_buffer_append (&tmp, &last, 1)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
/* offsets are fixed-field positions in a container schema. Validate the
 * first offset equals fixed_size, subsequent offsets are monotone and in
 * range. Caller can then validate each returned variable slice against its
 * type. */
static inline int
mulib_ssz_offsets (const void *p, size_t n, size_t fixed_size,
                   const size_t *positions, size_t count,
                   mulib_bin_slice *slices)
{
  if (!p || n > UINT32_MAX || fixed_size > n
      || (count && (!positions || !slices)) || (!count && fixed_size != n))
    return 0;
  size_t prev = fixed_size;
  for (size_t j = 0; j < count; ++j)
    {
      if (positions[j] > fixed_size || fixed_size - positions[j] < 4
          || (j
              && (positions[j] < positions[j - 1]
                  || positions[j] - positions[j - 1] < 4)))
        return 0;
      mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
      c.offset = positions[j];
      uint64_t v;
      if (!mulib_ssz_get_uint (&c, 4, &v) || v < prev || v > n
          || (!j && v != fixed_size))
        return 0;
      prev = (size_t)v;
    }
  for (size_t j = 0; j < count; ++j)
    {
      mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
      uint64_t a = 0, z = n;
      c.offset = positions[j];
      (void)mulib_ssz_get_uint (&c, 4, &a);
      if (j + 1 < count)
        {
          c.offset = positions[j + 1];
          (void)mulib_ssz_get_uint (&c, 4, &z);
        }
      slices[j].data = (const unsigned char *)p + (size_t)a;
      slices[j].length = (size_t)(z - a);
    }
  return 1;
}
#endif
