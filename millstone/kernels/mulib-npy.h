/** @file mulib-npy.h
 * @brief NumPy .npy files (versions 1, 2, 3) with non-object scalar dtypes.
 * Define MULIB_IMPL_NPY, ARRAYCONTAINER and BUFFER once. No Python runtime.
 */
#ifndef MULIB_NPY_H
#define MULIB_NPY_H
#include "mulib-arraycontainer.h"
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_npy
{
  unsigned version;
  mulib_arraycontainer_dtype_t dtype;
  mulib_arraycontainer_shape_t shape;
  const unsigned char *data;
  size_t size;
} mulib_npy_t;
/** Parse an entire NPY image; bound header bytes, validate exact payload size.
 * Borrows immutable input; output unchanged on failure. */
int mulib_npy_open (const void *bytes, size_t length, size_t header_limit,
                    mulib_npy_t *out);
/** Append a v1 NPY image, with modern 64-byte alignment. No implicit byte
 * swapping or transposition. Failure leaves destination unchanged. */
int mulib_npy_write (const mulib_npy_t *array, mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NPY) && !defined(MULIB_NPY_IMPLEMENTED)
#define MULIB_NPY_IMPLEMENTED
#include "detail/mulib-container-util.h"
static void
mulib_npy_ws_ (mulib_ct_cursor_ *c)
{
  while (c->pos < c->n && (c->p[c->pos] == ' ' || c->p[c->pos] == '\t'))
    ++c->pos;
}
static int
mulib_npy_char_ (mulib_ct_cursor_ *c, unsigned char b)
{
  mulib_npy_ws_ (c);
  if (c->pos == c->n || c->p[c->pos] != b) return 0;
  ++c->pos;
  return 1;
}
static int
mulib_npy_lit_ (mulib_ct_cursor_ *c, const char *s)
{
  size_t n = strlen (s);
  mulib_npy_ws_ (c);
  if (n > c->n - c->pos || memcmp (c->p + c->pos, s, n)) return 0;
  c->pos += n;
  return 1;
}
/* Only ASCII literal strings without escapes are meaningful in this profile. */
static int
mulib_npy_string_ (mulib_ct_cursor_ *c, const unsigned char **p, size_t *n)
{
  size_t start;
  unsigned quote;
  mulib_npy_ws_ (c);
  if (c->pos == c->n || (c->p[c->pos] != '\'' && c->p[c->pos] != '"')) return 0;
  quote = c->p[c->pos++];
  start = c->pos;
  while (c->pos < c->n && c->p[c->pos] != quote)
    {
      unsigned b = c->p[c->pos++];
      if (b < 32 || b >= 127 || b == '\\') return 0;
    }
  if (c->pos == c->n) return 0;
  *p = c->p + start; *n = c->pos++ - start;
  return 1;
}
static int
mulib_npy_shape_ (mulib_ct_cursor_ *c, mulib_arraycontainer_shape_t *s)
{
  if (!mulib_npy_char_ (c, '(')) return 0;
  if (mulib_npy_char_ (c, ')')) return 1;
  for (;;)
    {
      size_t start, d;
      mulib_npy_ws_ (c);
      start = c->pos;
      while (c->pos < c->n && c->p[c->pos] >= '0' && c->p[c->pos] <= '9')
        ++c->pos;
      if (s->rank == MULIB_ARRAYCONTAINER_MAX_RANK
          || !mulib_ct_dec_ (c->p + start, c->pos - start, &d)
          || (c->p[start] == '0' && c->pos - start > 1)) return 0;
      s->dims[s->rank++] = d;
      if (mulib_npy_char_ (c, ','))
        {
          if (mulib_npy_char_ (c, ')')) return 1;
        }
      else return s->rank > 1 && mulib_npy_char_ (c, ')');
    }
}
int
mulib_npy_open (const void *bytes, size_t n, size_t header_limit, mulib_npy_t *out)
{
  const unsigned char *b = (const unsigned char *)bytes;
  mulib_npy_t a;
  size_t intro, hlen, size;
  mulib_ct_cursor_ c;
  unsigned flags = 0;
  memset (&a, 0, sizeof a);
  if (!b || !out || n < 10 || memcmp (b, "\223NUMPY", 6)
      || b[6] < 1 || b[6] > 3 || b[7] != 0) return 0;
  a.version = b[6]; intro = a.version == 1 ? 10 : 12;
  if (n < intro) return 0;
  hlen = (size_t)mulib_ct_load_ (b + 8, (unsigned)(intro - 8), 0);
  if (!hlen || hlen > n - intro || hlen > header_limit
      || (intro + hlen) % 16 || b[intro + hlen - 1] != '\n') return 0;
  c.p = b + intro; c.n = hlen - 1; c.pos = 0;
  if (!mulib_npy_char_ (&c, '{')) return 0;
  for (;;)
    {
      const unsigned char *key, *v;
      size_t len, vlen;
      unsigned bit;
      if (!mulib_npy_string_ (&c, &key, &len) || !mulib_npy_char_ (&c, ':')) return 0;
      if (len == 5 && !memcmp (key, "descr", 5))
        {
          bit = 1;
          if (!mulib_npy_string_ (&c, &v, &vlen)
              || !mulib_arraycontainer_dtype_parse ((const char *)v, vlen, &a.dtype)) return 0;
        }
      else if (len == 13 && !memcmp (key, "fortran_order", 13))
        {
          bit = 2;
          if (mulib_npy_lit_ (&c, "True")) a.shape.fortran_order = 1;
          else if (mulib_npy_lit_ (&c, "False")) a.shape.fortran_order = 0;
          else return 0;
        }
      else if (len == 5 && !memcmp (key, "shape", 5))
        {
          bit = 4;
          if (!mulib_npy_shape_ (&c, &a.shape)) return 0;
        }
      else return 0;
      if (flags & bit) return 0;
      flags |= bit;
      if (mulib_npy_char_ (&c, '}')) break;
      if (!mulib_npy_char_ (&c, ',')) return 0;
      if (mulib_npy_char_ (&c, '}')) break;
    }
  mulib_npy_ws_ (&c);
  if (c.pos != c.n || flags != 7
      || !mulib_arraycontainer_size (&a.shape, a.dtype.width, &size)
      || size != n - intro - hlen) return 0;
  a.data = b + intro + hlen; a.size = size;
  *out = a;
  return 1;
}
int
mulib_npy_write (const mulib_npy_t *a, mulib_buffer_t *out)
{
  char dtype[64], header[2048];
  unsigned char prefix[10] = {0x93, 'N','U','M','P','Y',1,0,0,0};
  size_t bytes, used, pad;
  int k, ok;
  mulib_buffer_t tmp;
  if (!a || !out || (!a->data && a->size)
      || !mulib_arraycontainer_dtype_format (&a->dtype, dtype, sizeof dtype)
      || !mulib_arraycontainer_size (&a->shape, a->dtype.width, &bytes) || bytes != a->size)
    return 0;
  k = snprintf (header, sizeof header, "{'descr': '%s', 'fortran_order': %s, 'shape': (",
                dtype, a->shape.fortran_order ? "True" : "False");
  if (k < 0 || (size_t)k >= sizeof header) return 0;
  used = (size_t)k;
  for (size_t i = 0; i < a->shape.rank; ++i)
    {
      k = snprintf (header + used, sizeof header - used, "%zu,", a->shape.dims[i]);
      if (k < 0 || (size_t)k >= sizeof header - used) return 0;
      used += (size_t)k;
    }
  if (sizeof header - used < 64 + 4) return 0;
  memcpy (header + used, "), }", 4); used += 4;
  pad = 64 - ((10 + used) % 64);
  memset (header + used, ' ', pad - 1);
  header[used + pad - 1] = '\n';
  used += pad;
  mulib_ct_store_ (prefix + 8, 2, used, 0);
  mulib_buffer_init (&tmp);
  ok = mulib_buffer_append (&tmp, prefix, sizeof prefix)
       && mulib_buffer_append (&tmp, header, used)
       && mulib_buffer_append (&tmp, a->data, a->size)
       && mulib_buffer_append (out, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
