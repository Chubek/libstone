/** @file mulib-zarr.h
 * @brief Zarr v2 uncompressed, unfiltered dense arrays, independent of store.
 * Define MULIB_IMPL_ZARR, ARRAYCONTAINER, JSON, BUFFER and JSON deps. */
#ifndef MULIB_ZARR_H
#define MULIB_ZARR_H
#include "mulib-arraycontainer.h"
#include "mulib-binfile.h"
#include "mulib-json.h"
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_zarr
{
  mulib_arraycontainer_dtype_t dtype;
  mulib_arraycontainer_shape_t shape;
  size_t chunks[MULIB_ARRAYCONTAINER_MAX_RANK];
  char dimension_separator;
  mulib_json_t *metadata; /* owned; zero-initialize before open */
  const mulib_json_t *fill_value; /* borrowed from metadata; not synthesized */
} mulib_zarr_t;
/** Parse .zarray metadata. Strict Zarr v2 profile: simple dtype, null
 * compressor, null/empty filters. Reject unknown keys/duplicates. */
int mulib_zarr_open (const char *json, size_t length, size_t max_header, mulib_zarr_t *out);
void mulib_zarr_close (mulib_zarr_t *z);
/** Serialize .zarray metadata (no NUL terminator appended). For caller-created
 * objects supply a borrowed JSON scalar, a two-component array for complex
 * dtypes, or NULL for fill_value. */
int mulib_zarr_write (const mulib_zarr_t *, mulib_buffer_t *out);
/** Generate key for logical chunk indices, validating bounds. Capacity
 * includes terminating NUL. Scalars use '0'. */
int mulib_zarr_chunk_key (const mulib_zarr_t *, const size_t *chunk_index,
                          char *key, size_t capacity);
/** Compute full storage bytes of an uncompressed chunk. */
int mulib_zarr_chunk_size (const mulib_zarr_t *, size_t *bytes);
/** Validate exact chunk byte length. Return logical in-bounds extents for
 * boundary chunks; stored chunks remain full-size. */
int mulib_zarr_chunk_validate (const mulib_zarr_t *, const size_t *chunk_index,
                               const void *data, size_t size,
                               size_t *logical_extents);
/** Borrow an encoded element from a full-sized chunk. cell is relative to
 * the chunk and must be in bounds of the logical array, excluding edge
 * padding. For scalars both index arrays may be NULL. */
int mulib_zarr_chunk_element (const mulib_zarr_t *, const size_t *chunk_index,
                              const size_t *cell, const void *data, size_t size,
                              mulib_binfile_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ZARR) && !defined(MULIB_ZARR_IMPLEMENTED)
#define MULIB_ZARR_IMPLEMENTED
#include "detail/mulib-container-json.h"
#include <stdio.h>
void
mulib_zarr_close (mulib_zarr_t *z)
{
  if (z) { mulib_json_destroy (z->metadata); memset (z, 0, sizeof *z); }
}
static int
mulib_zarr_complex_component_ (const mulib_json_t *v)
{
  size_t len;
  const char *text;
  if (mulib_json_typeof (v) == MULIB_JSON_NUMBER) return 1;
  text = mulib_json_text (v, &len);
  return text && ((len == 3 && !memcmp (text, "NaN", 3))
                  || (len == 8 && !memcmp (text, "Infinity", 8))
                  || (len == 9 && !memcmp (text, "-Infinity", 9)));
}
static int
mulib_zarr_fill_ (const mulib_json_t *v, char kind)
{
  mulib_json_type t = mulib_json_typeof (v);
  if (t == MULIB_JSON_ARRAY)
    return kind == 'c' && mulib_json_size (v) == 2
      && mulib_zarr_complex_component_ (mulib_json_at (v, 0))
      && mulib_zarr_complex_component_ (mulib_json_at (v, 1));
  return t == MULIB_JSON_NULL || t == MULIB_JSON_BOOL || t == MULIB_JSON_NUMBER
      || t == MULIB_JSON_STRING;
}
int
mulib_zarr_chunk_size (const mulib_zarr_t *z, size_t *out)
{
  mulib_arraycontainer_shape_t s;
  if (!z || !out || z->shape.rank > MULIB_ARRAYCONTAINER_MAX_RANK) return 0;
  s = z->shape;
  for (size_t i = 0; i < s.rank; ++i)
    {
      if (!z->chunks[i]) return 0;
      s.dims[i] = z->chunks[i];
    }
  return mulib_arraycontainer_size (&s, z->dtype.width, out);
}
int
mulib_zarr_open (const char *json, size_t n, size_t limit, mulib_zarr_t *out)
{
  mulib_zarr_t z;
  const mulib_json_t *shape, *chunks, *v, *filters;
  const char *p;
  size_t len, version, bytes;
  memset (&z, 0, sizeof z);
  if (!json || !out || out->metadata || n > limit) return 0;
  z.metadata = mulib_ct_json_parse_ (json, n, 1);
  if (!z.metadata || mulib_json_typeof (z.metadata) != MULIB_JSON_OBJECT
      || !mulib_ct_json_size_ (mulib_json_get (z.metadata, "zarr_format"), &version)
      || version != 2) goto fail;
  v = mulib_json_get (z.metadata, "compressor");
  if (!v || mulib_json_typeof (v) != MULIB_JSON_NULL) goto fail;
  filters = mulib_json_get (z.metadata, "filters");
  if (!filters || (mulib_json_typeof (filters) != MULIB_JSON_NULL
                   && (mulib_json_typeof (filters) != MULIB_JSON_ARRAY
                       || mulib_json_size (filters)))) goto fail;
  z.fill_value = mulib_json_get (z.metadata, "fill_value");
  p = mulib_json_text (mulib_json_get (z.metadata, "dtype"), &len);
  if (!p || !mulib_arraycontainer_dtype_parse (p, len, &z.dtype) || !z.dtype.width
      || !z.fill_value || !mulib_zarr_fill_ (z.fill_value, z.dtype.kind)) goto fail;
  p = mulib_json_text (mulib_json_get (z.metadata, "order"), &len);
  if (!p || len != 1 || (*p != 'C' && *p != 'F')) goto fail;
  z.shape.fortran_order = *p == 'F';
  v = mulib_json_get (z.metadata, "dimension_separator");
  z.dimension_separator = '.';
  if (v)
    {
      p = mulib_json_text (v, &len);
      if (!p || len != 1 || (*p != '.' && *p != '/')) goto fail;
      z.dimension_separator = *p;
    }
  if (mulib_json_size (z.metadata) != (size_t)(8 + (v != NULL))) goto fail;
  shape = mulib_json_get (z.metadata, "shape");
  chunks = mulib_json_get (z.metadata, "chunks");
  if (mulib_json_typeof (shape) != MULIB_JSON_ARRAY
      || mulib_json_typeof (chunks) != MULIB_JSON_ARRAY
      || (z.shape.rank = mulib_json_size (shape)) > MULIB_ARRAYCONTAINER_MAX_RANK
      || mulib_json_size (chunks) != z.shape.rank) goto fail;
  for (size_t i = 0; i < z.shape.rank; ++i)
    if (!mulib_ct_json_size_ (mulib_json_at (shape, i), &z.shape.dims[i])
        || !mulib_ct_json_size_ (mulib_json_at (chunks, i), &z.chunks[i]) || !z.chunks[i]) goto fail;
  if (!mulib_zarr_chunk_size (&z, &bytes)) goto fail;
  *out = z;
  return 1;
fail:
  mulib_zarr_close (&z);
  return 0;
}
static int
mulib_zarr_set_ (mulib_json_t *o, const char *key, mulib_json_t *v)
{
  if (v && mulib_json_set (o, key, v)) return 1;
  mulib_json_destroy (v);
  return 0;
}
static int
mulib_zarr_num_ (mulib_json_t *a, size_t n)
{
  mulib_json_t *v;
  if ((uint64_t)n > UINT64_C (9007199254740991)) return 0;
  v = mulib_json_number ((double)n);
  if (v && mulib_json_append (a, v)) return 1;
  mulib_json_destroy (v);
  return 0;
}
int
mulib_zarr_write (const mulib_zarr_t *z, mulib_buffer_t *out)
{
  mulib_json_t *o = NULL, *shape = NULL, *chunks = NULL, *fill = NULL;
  char dtype[64], sep[2] = {0, 0};
  char *json = NULL, *fill_json = NULL;
  size_t bytes;
  int ok = 0;
  if (!z || !out || !z->dtype.width || !mulib_zarr_chunk_size (z, &bytes)
      || !mulib_arraycontainer_dtype_format (&z->dtype, dtype, sizeof dtype)
      || (z->dimension_separator != '.' && z->dimension_separator != '/')
      || !mulib_zarr_fill_ (z->fill_value, z->dtype.kind)) return 0;
  sep[0] = z->dimension_separator;
  o = mulib_json_new (MULIB_JSON_OBJECT);
  shape = mulib_json_new (MULIB_JSON_ARRAY);
  chunks = mulib_json_new (MULIB_JSON_ARRAY);
  if (!o || !shape || !chunks) goto done;
  for (size_t i = 0; i < z->shape.rank; ++i)
    if (!mulib_zarr_num_ (shape, z->shape.dims[i])
        || !mulib_zarr_num_ (chunks, z->chunks[i])) goto done;
  fill_json = z->fill_value ? mulib_json_stringify (z->fill_value, 0) : NULL;
  if (z->fill_value && !fill_json) goto done;
  fill = fill_json ? mulib_json_parse (fill_json, strlen (fill_json), NULL)
                   : mulib_json_new (MULIB_JSON_NULL);
  if (!fill || !mulib_json_set (o, "fill_value", fill)) goto done;
  fill = NULL;
  if (!mulib_json_set (o, "shape", shape)) goto done;
  shape = NULL;
  if (!mulib_json_set (o, "chunks", chunks)) goto done;
  chunks = NULL;
  if (!mulib_zarr_set_ (o, "zarr_format", mulib_json_number (2))
      || !mulib_zarr_set_ (o, "dtype", mulib_json_string (dtype))
      || !mulib_zarr_set_ (o, "order", mulib_json_string (z->shape.fortran_order ? "F" : "C"))
      || !mulib_zarr_set_ (o, "dimension_separator", mulib_json_string (sep))
      || !mulib_zarr_set_ (o, "compressor", mulib_json_new (MULIB_JSON_NULL))
      || !mulib_zarr_set_ (o, "filters", mulib_json_new (MULIB_JSON_NULL))) goto done;
  json = mulib_json_stringify (o, 0);
  ok = json && mulib_buffer_append (out, json, strlen (json));
done:
  free (json); free (fill_json);
  mulib_json_destroy (fill); mulib_json_destroy (shape); mulib_json_destroy (chunks);
  mulib_json_destroy (o);
  return ok;
}
static int
mulib_zarr_extents_ (const mulib_zarr_t *z, const size_t *index, size_t *ext)
{
  if (!z || z->shape.rank > MULIB_ARRAYCONTAINER_MAX_RANK
      || (!index && z->shape.rank)) return 0;
  for (size_t i = 0; i < z->shape.rank; ++i)
    {
      size_t start;
      if (!z->chunks[i] || !mulib_ct_mul_ (index[i], z->chunks[i], &start)
          || start >= z->shape.dims[i]) return 0;
      if (ext) ext[i] = z->shape.dims[i] - start < z->chunks[i]
                     ? z->shape.dims[i] - start : z->chunks[i];
    }
  return 1;
}
int
mulib_zarr_chunk_key (const mulib_zarr_t *z, const size_t *index, char *key, size_t cap)
{
  char tmp[MULIB_ARRAYCONTAINER_MAX_RANK * (sizeof (size_t) * 3 + 1) + 1];
  size_t used = 0;
  if (!key || !mulib_zarr_extents_ (z, index, NULL)
      || (z->dimension_separator != '.' && z->dimension_separator != '/')) return 0;
  if (!z->shape.rank) tmp[used++] = '0';
  for (size_t i = 0; i < z->shape.rank; ++i)
    {
      int n;
      if (i) tmp[used++] = z->dimension_separator;
      n = snprintf (tmp + used, sizeof tmp - used, "%zu", index[i]);
      if (n < 0 || (size_t)n >= sizeof tmp - used) return 0;
      used += (size_t)n;
    }
  if (used >= cap) return 0;
  tmp[used] = 0; memcpy (key, tmp, used + 1);
  return 1;
}
int
mulib_zarr_chunk_validate (const mulib_zarr_t *z, const size_t *index,
                           const void *data, size_t size, size_t *logical)
{
  size_t n, ext[MULIB_ARRAYCONTAINER_MAX_RANK];
  if ((!data && size) || !mulib_zarr_chunk_size (z, &n) || n != size
      || !mulib_zarr_extents_ (z, index, ext)) return 0;
  if (logical) memcpy (logical, ext, z->shape.rank * sizeof *logical);
  return 1;
}
int
mulib_zarr_chunk_element (const mulib_zarr_t *z, const size_t *index,
                          const size_t *cell, const void *data, size_t n,
                          mulib_binfile_t *out)
{
  mulib_arraycontainer_shape_t storage;
  size_t extents[MULIB_ARRAYCONTAINER_MAX_RANK], offset;
  if (!out || !mulib_zarr_chunk_validate (z, index, data, n, extents)
      || (!cell && z->shape.rank)) return 0;
  storage = z->shape;
  for (size_t i = 0; i < storage.rank; ++i)
    {
      if (cell[i] >= extents[i]) return 0;
      storage.dims[i] = z->chunks[i];
    }
  if (!mulib_arraycontainer_offset (&storage, z->dtype.width, cell, &offset)) return 0;
  out->data = (const unsigned char *)data + offset;
  out->size = z->dtype.width;
  return 1;
}
#endif
