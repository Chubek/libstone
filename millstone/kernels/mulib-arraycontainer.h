/** @file mulib-arraycontainer.h
 * @brief Checked dense-array dtype, shape, size and logical indexing.
 * Define MULIB_IMPL_ARRAYCONTAINER in one translation unit.
 * Fixed-rank, allocation-free; raw bytes retain their encoded byte order. */
#ifndef MULIB_ARRAYCONTAINER_H
#define MULIB_ARRAYCONTAINER_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_ARRAYCONTAINER_MAX_RANK 32
typedef struct mulib_arraycontainer_dtype
{
  char byteorder;  /* '<', '>', '|'; '=' accepted for one-byte types only */
  char kind;       /* b bool, i/u integers, f float, c complex, S/U/V bytes */
  size_t width;    /* Size in bytes, including both components of complex */
} mulib_arraycontainer_dtype_t;
typedef struct mulib_arraycontainer_shape
{
  size_t rank;
  size_t dims[MULIB_ARRAYCONTAINER_MAX_RANK];
  int fortran_order;
} mulib_arraycontainer_shape_t;
/** Parse a simple NumPy dtype string. Reject structured, object, native-endian
 * multi-byte, datetime, and pickle-bearing types. */
int mulib_arraycontainer_dtype_parse (const char *descr, size_t length,
                                      mulib_arraycontainer_dtype_t *out);
/** Format a checked dtype. Buffer is NUL terminated on success. */
int mulib_arraycontainer_dtype_format (const mulib_arraycontainer_dtype_t *,
                                       char *out, size_t capacity);
/** Compute dense storage size, with rank 0 denoting a scalar. */
int mulib_arraycontainer_size (const mulib_arraycontainer_shape_t *,
                               size_t item_size, size_t *out);
/** Compute byte offset for coordinates in the indicated C/Fortran order. */
int mulib_arraycontainer_offset (const mulib_arraycontainer_shape_t *,
                                 size_t item_size, const size_t *indices,
                                 size_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ARRAYCONTAINER) && !defined(MULIB_ARRAYCONTAINER_IMPLEMENTED)
#define MULIB_ARRAYCONTAINER_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include <stdio.h>
int
mulib_arraycontainer_dtype_parse (const char *p, size_t n,
                                  mulib_arraycontainer_dtype_t *out)
{
  mulib_arraycontainer_dtype_t d;
  if (!p || !out || n < 3 || !mulib_ct_dec_ ((const unsigned char *)p + 2, n - 2, &d.width)
      || (p[2] == '0' && n > 3)) return 0;
  d.byteorder = p[0]; d.kind = p[1];
  switch (d.kind)
    {
    case 'b': if (d.width != 1) return 0; break;
    case 'i': case 'u':
      if (d.width != 1 && d.width != 2 && d.width != 4 && d.width != 8) return 0;
      break;
    case 'f': if (d.width != 2 && d.width != 4 && d.width != 8 && d.width != 16) return 0; break;
    case 'c': if (d.width != 8 && d.width != 16 && d.width != 32) return 0; break;
    case 'U': if (!mulib_ct_mul_ (d.width, 4, &d.width)) return 0; break;
    case 'S': case 'V': break;
    default: return 0;
    }
  if (d.kind == 'S' || d.kind == 'V')
    { if (d.byteorder != '|') return 0; }
  else if (d.width == 1 && d.kind != 'U')
    {
      if (d.byteorder != '|' && d.byteorder != '=' && d.byteorder != '<' && d.byteorder != '>') return 0;
      d.byteorder = '|';
    }
  else if (d.byteorder != '<' && d.byteorder != '>') return 0;
  *out = d;
  return 1;
}
int
mulib_arraycontainer_dtype_format (const mulib_arraycontainer_dtype_t *d,
                                   char *out, size_t capacity)
{
  char b[64];
  mulib_arraycontainer_dtype_t check;
  int n;
  if (!d || !out || (d->kind == 'U' && d->width % 4)) return 0;
  n = snprintf (b, sizeof b, "%c%c%zu", d->byteorder, d->kind,
                d->kind == 'U' ? d->width / 4 : d->width);
  if (n < 0 || (size_t)n >= sizeof b || (size_t)n >= capacity
      || !mulib_arraycontainer_dtype_parse (b, (size_t)n, &check)
      || check.width != d->width || check.kind != d->kind) return 0;
  memcpy (out, b, (size_t)n + 1);
  return 1;
}
int
mulib_arraycontainer_size (const mulib_arraycontainer_shape_t *s,
                           size_t item, size_t *out)
{
  size_t total = item;
  if (!s || !out || s->rank > MULIB_ARRAYCONTAINER_MAX_RANK
      || (s->fortran_order != 0 && s->fortran_order != 1)) return 0;
  for (size_t i = 0; i < s->rank; ++i)
    if (!s->dims[i]) { *out = 0; return 1; }
  for (size_t i = 0; i < s->rank; ++i)
    if (!mulib_ct_mul_ (total, s->dims[i], &total)) return 0;
  *out = total;
  return 1;
}
int
mulib_arraycontainer_offset (const mulib_arraycontainer_shape_t *s,
                             size_t item, const size_t *indices, size_t *out)
{
  size_t offset = 0, bytes;
  if (!s || !out || (!indices && s->rank)
      || !mulib_arraycontainer_size (s, item, &bytes) || !bytes) return 0;
  for (size_t i = 0; i < s->rank; ++i)
    {
      size_t k = s->fortran_order ? s->rank - 1 - i : i;
      if (indices[k] >= s->dims[k]
          || !mulib_ct_mul_ (offset, s->dims[k], &offset)
          || !mulib_ct_add_ (offset, indices[k], &offset)) return 0;
    }
  if (!mulib_ct_mul_ (offset, item, &offset) || offset >= bytes) return 0;
  *out = offset;
  return 1;
}
#endif
