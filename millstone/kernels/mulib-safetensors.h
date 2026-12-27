/** @file mulib-safetensors.h
 * @brief SafeTensors metadata, bounded tensor views, and dense-file writer.
 * Define MULIB_IMPL_SAFETENSORS, ARRAYCONTAINER, JSON, BUFFER and JSON deps.
 */
#ifndef MULIB_SAFETENSORS_H
#define MULIB_SAFETENSORS_H
#include "mulib-arraycontainer.h"
#include "mulib-json.h"
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_safetensors_dtype
{
  MULIB_SAFETENSORS_BOOL, MULIB_SAFETENSORS_U8, MULIB_SAFETENSORS_I8,
  MULIB_SAFETENSORS_F8_E4M3, MULIB_SAFETENSORS_F8_E5M2,
  MULIB_SAFETENSORS_I16, MULIB_SAFETENSORS_U16, MULIB_SAFETENSORS_F16,
  MULIB_SAFETENSORS_BF16, MULIB_SAFETENSORS_I32, MULIB_SAFETENSORS_U32,
  MULIB_SAFETENSORS_F32, MULIB_SAFETENSORS_I64, MULIB_SAFETENSORS_U64,
  MULIB_SAFETENSORS_F64
} mulib_safetensors_dtype;
typedef struct mulib_safetensors_tensor
{
  const char *name;
  size_t name_length;
  mulib_safetensors_dtype dtype;
  mulib_arraycontainer_shape_t shape;
  const unsigned char *data;
  size_t size;
} mulib_safetensors_tensor_t;
typedef struct mulib_safetensors
{
  mulib_json_t *header;
  const mulib_json_t *metadata; /* borrowed owned-by-header string map */
  size_t count;
  mulib_safetensors_tensor_t *tensors; /* file order; borrowed data */
} mulib_safetensors_t;
/** Open exact file. Requires zero-initialized reader. Rejects holes, overlaps,
 * duplicate names/keys, unsupported dtypes, and nonintegral/rounded offsets.
 * Caller owns input and must keep it alive. */
int mulib_safetensors_open (const void *bytes, size_t length,
                            size_t max_header, size_t max_tensors,
                            mulib_safetensors_t *out);
void mulib_safetensors_close (mulib_safetensors_t *reader);
/** Width in bytes; zero means unknown dtype. */
size_t mulib_safetensors_width (mulib_safetensors_dtype);
/** Return exact named tensor, or NULL. */
const mulib_safetensors_tensor_t *mulib_safetensors_find
  (const mulib_safetensors_t *, const char *name, size_t name_length);
/** Serialize complete little-endian dense file, packing tensors in caller
 * order. Optional metadata is an object containing string values only. */
int mulib_safetensors_write (const mulib_safetensors_tensor_t *tensors,
                             size_t count, const mulib_json_t *metadata,
                             size_t max_header, mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SAFETENSORS) && !defined(MULIB_SAFETENSORS_IMPLEMENTED)
#define MULIB_SAFETENSORS_IMPLEMENTED
#include "detail/mulib-container-json.h"
#include "mulib-utf8.h"
static const char *const mulib_st_dtype_names_[] = {
  "BOOL","U8","I8","F8_E4M3","F8_E5M2","I16","U16","F16","BF16",
  "I32","U32","F32","I64","U64","F64"
};
static const unsigned mulib_st_dtype_sizes_[] = {
  1,1,1,1,1,2,2,2,2,4,4,4,8,8,8
};
size_t
mulib_safetensors_width (mulib_safetensors_dtype t)
{
  return (unsigned)t < sizeof mulib_st_dtype_sizes_ / sizeof *mulib_st_dtype_sizes_
       ? mulib_st_dtype_sizes_[t] : 0;
}
static int
mulib_st_dtype_ (const mulib_json_t *v, mulib_safetensors_dtype *out)
{
  size_t n;
  const char *p = mulib_json_text (v, &n);
  if (!p) return 0;
  for (unsigned i = 0; i < sizeof mulib_st_dtype_sizes_ / sizeof *mulib_st_dtype_sizes_; ++i)
    if (strlen (mulib_st_dtype_names_[i]) == n && !memcmp (p, mulib_st_dtype_names_[i], n))
      { *out = (mulib_safetensors_dtype)i; return 1; }
  return 0;
}
static int
mulib_st_metadata_ (const mulib_json_t *v)
{
  if (!v || mulib_json_typeof (v) != MULIB_JSON_OBJECT) return 0;
  for (size_t i = 0; i < mulib_json_size (v); ++i)
    if (mulib_json_typeof (mulib_json_at (v, i)) != MULIB_JSON_STRING) return 0;
  return 1;
}
static int
mulib_st_cmp_ (const void *a, const void *b)
{
  const mulib_safetensors_tensor_t *x = (const mulib_safetensors_tensor_t *)a;
  const mulib_safetensors_tensor_t *y = (const mulib_safetensors_tensor_t *)b;
  if (x->data < y->data) return -1;
  if (x->data > y->data) return 1;
  return x->size < y->size ? -1 : x->size > y->size;
}
void
mulib_safetensors_close (mulib_safetensors_t *r)
{
  if (r)
    {
      free (r->tensors);
      mulib_json_destroy (r->header);
      memset (r, 0, sizeof *r);
    }
}
int
mulib_safetensors_open (const void *bytes, size_t n, size_t max_header,
                        size_t max_tensors, mulib_safetensors_t *out)
{
  mulib_safetensors_t r;
  const unsigned char *b = (const unsigned char *)bytes, *data;
  uint64_t raw;
  size_t hlen, size, offset = 0;
  memset (&r, 0, sizeof r);
  if (!b || !out || out->header || out->tensors || out->metadata || out->count || n < 9)
    return 0;
  raw = mulib_ct_load_ (b, 8, 0);
  /* The reference implementation enforces a 100 MB maximum header. */
  if (!raw || raw > 100000000 || raw > n - 8 || raw > max_header || b[8] != '{') return 0;
  hlen = (size_t)raw;
  data = b + 8 + hlen; size = n - 8 - hlen;
  r.header = mulib_ct_json_parse_ (b + 8, hlen, 0);
  if (!r.header || mulib_json_typeof (r.header) != MULIB_JSON_OBJECT) goto fail;
  r.metadata = mulib_json_get (r.header, "__metadata__");
  if (r.metadata && !mulib_st_metadata_ (r.metadata)) goto fail;
  r.count = mulib_json_size (r.header) - (r.metadata != NULL);
  if (r.count > max_tensors || r.count > SIZE_MAX / sizeof *r.tensors) goto fail;
  r.tensors = (mulib_safetensors_tensor_t *)calloc (r.count ? r.count : 1, sizeof *r.tensors);
  if (!r.tensors) goto fail;
  for (size_t i = 0, j = 0; i < mulib_json_size (r.header); ++i)
    {
      const mulib_json_t *obj = mulib_json_at (r.header, i), *shape, *offs;
      size_t namelen, lo, hi;
      const char *name = mulib_json_key (r.header, i, &namelen);
      mulib_safetensors_tensor_t *t;
      if (obj == r.metadata) continue;
      t = r.tensors + j++;
      if (mulib_json_typeof (obj) != MULIB_JSON_OBJECT || mulib_json_size (obj) != 3
          || !mulib_st_dtype_ (mulib_json_get (obj, "dtype"), &t->dtype)) goto fail;
      t->name = name; t->name_length = namelen;
      shape = mulib_json_get (obj, "shape"); offs = mulib_json_get (obj, "data_offsets");
      if (mulib_json_typeof (shape) != MULIB_JSON_ARRAY
          || (t->shape.rank = mulib_json_size (shape)) > MULIB_ARRAYCONTAINER_MAX_RANK
          || mulib_json_typeof (offs) != MULIB_JSON_ARRAY || mulib_json_size (offs) != 2
          || !mulib_ct_json_size_ (mulib_json_at (offs, 0), &lo)
          || !mulib_ct_json_size_ (mulib_json_at (offs, 1), &hi)
          || lo > hi || hi > size) goto fail;
      for (size_t k = 0; k < t->shape.rank; ++k)
        if (!mulib_ct_json_size_ (mulib_json_at (shape, k), &t->shape.dims[k])) goto fail;
      if (!mulib_arraycontainer_size (&t->shape, mulib_safetensors_width (t->dtype), &t->size)
          || t->size != hi - lo) goto fail;
      t->data = data + lo;
    }
  qsort (r.tensors, r.count, sizeof *r.tensors, mulib_st_cmp_);
  for (size_t i = 0; i < r.count; ++i)
    {
      if (r.tensors[i].data != data + offset || r.tensors[i].size > size - offset) goto fail;
      offset += r.tensors[i].size;
    }
  if (offset != size) goto fail;
  *out = r;
  return 1;
fail:
  mulib_safetensors_close (&r);
  return 0;
}
const mulib_safetensors_tensor_t *
mulib_safetensors_find (const mulib_safetensors_t *r, const char *p, size_t n)
{
  if (!r || !p) return NULL;
  for (size_t i = 0; i < r->count; ++i)
    if (r->tensors[i].name_length == n && !memcmp (r->tensors[i].name, p, n))
      return r->tensors + i;
  return NULL;
}
/* Transfer ownership only on success. */
static int
mulib_st_set_ (mulib_json_t *o, const char *k, mulib_json_t *v)
{
  if (v && mulib_json_set (o, k, v)) return 1;
  mulib_json_destroy (v);
  return 0;
}
static int
mulib_st_push_num_ (mulib_json_t *o, size_t n)
{
  mulib_json_t *v;
  if ((uint64_t)n > UINT64_C (9007199254740991)) return 0;
  v = mulib_json_number ((double)n);
  if (v && mulib_json_append (o, v)) return 1;
  mulib_json_destroy (v);
  return 0;
}
int
mulib_safetensors_write (const mulib_safetensors_tensor_t *tensors,
                         size_t count, const mulib_json_t *metadata,
                         size_t max_header, mulib_buffer_t *out)
{
  mulib_json_t *o = NULL, *m = NULL, *obj = NULL, *shape = NULL, *offs = NULL;
  size_t total = 0, len, padded;
  char *json = NULL;
  unsigned char prefix[8], padding[8] = {' ',' ',' ',' ',' ',' ',' ',' '};
  mulib_buffer_t tmp;
  int ok = 0;
  mulib_buffer_init (&tmp);
  if (!out || (!tensors && count) || (metadata && !mulib_st_metadata_ (metadata))) return 0;
  o = mulib_json_new (MULIB_JSON_OBJECT);
  if (!o) goto done;
  if (metadata)
    {
      m = mulib_json_new (MULIB_JSON_OBJECT);
      if (!m) goto done;
      for (size_t i = 0; i < mulib_json_size (metadata); ++i)
        {
          size_t klen, vlen;
          const char *key = mulib_json_key (metadata, i, &klen);
          const char *v = mulib_json_text (mulib_json_at (metadata, i), &vlen);
          mulib_json_t *copy = mulib_json_string_n (v, vlen);
          if (!copy || !mulib_json_set_n (m, key, klen, copy))
            { mulib_json_destroy (copy); goto done; }
        }
      if (!mulib_json_set (o, "__metadata__", m)) goto done;
      m = NULL;
    }
  for (size_t i = 0; i < count; ++i)
    {
      const mulib_safetensors_tensor_t *t = tensors + i;
      size_t size, width = mulib_safetensors_width (t->dtype), end;
      if (!t->name || !width || (!t->data && t->size)
          || (t->name_length == 12 && !memcmp (t->name, "__metadata__", 12))
          || !mulib_utf8_validate ((const unsigned char *)t->name, t->name_length)
          || mulib_json_get_n (o, t->name, t->name_length)
          || t->shape.fortran_order || !mulib_arraycontainer_size (&t->shape, width, &size)
          || size != t->size || !mulib_ct_add_ (total, size, &end)) goto done;
      obj = mulib_json_new (MULIB_JSON_OBJECT);
      shape = mulib_json_new (MULIB_JSON_ARRAY);
      offs = mulib_json_new (MULIB_JSON_ARRAY);
      if (!obj || !shape || !offs
          || !mulib_st_set_ (obj, "dtype", mulib_json_string (mulib_st_dtype_names_[t->dtype]))) goto done;
      for (size_t j = 0; j < t->shape.rank; ++j)
        if (!mulib_st_push_num_ (shape, t->shape.dims[j])) goto done;
      if (!mulib_st_push_num_ (offs, total) || !mulib_st_push_num_ (offs, end)
          || !mulib_json_set (obj, "shape", shape)) goto done;
      shape = NULL;
      if (!mulib_json_set (obj, "data_offsets", offs)) goto done;
      offs = NULL;
      if (!mulib_json_set_n (o, t->name, t->name_length, obj)) goto done;
      obj = NULL;
      total = end;
    }
  json = mulib_json_stringify (o, 0);
  if (!json) goto done;
  len = strlen (json);
  if (!mulib_ct_add_ (len, (8 - len % 8) % 8, &padded)
      || padded > max_header || padded > 100000000) goto done;
  mulib_ct_store_ (prefix, 8, padded, 0);
  if (!mulib_buffer_append (&tmp, prefix, 8)
      || !mulib_buffer_append (&tmp, json, len)
      || !mulib_buffer_append (&tmp, padding, padded - len)) goto done;
  for (size_t i = 0; i < count; ++i)
    if (!mulib_buffer_append (&tmp, tensors[i].data, tensors[i].size)) goto done;
  ok = mulib_buffer_append (out, tmp.data, tmp.length);
done:
  free (json); mulib_buffer_free (&tmp);
  mulib_json_destroy (obj); mulib_json_destroy (shape); mulib_json_destroy (offs);
  mulib_json_destroy (m); mulib_json_destroy (o);
  return ok;
}
#endif
