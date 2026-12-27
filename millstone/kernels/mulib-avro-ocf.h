/** @file mulib-avro-ocf.h
 * @brief Apache Avro Object Container File framing, metadata and blocks.
 * Define MULIB_IMPL_AVRO_OCF, VARINT, UTF8, JSON, BUFFER, DEFLATE, JSON deps.
 * Record bytes remain schema-directed; this API does not parse Avro records.
 */
#ifndef MULIB_AVRO_OCF_H
#define MULIB_AVRO_OCF_H
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_avro_ocf_codec
{
  MULIB_AVRO_OCF_NULL = 0, MULIB_AVRO_OCF_DEFLATE = 1
} mulib_avro_ocf_codec;
typedef struct mulib_avro_ocf_metadata
{
  const unsigned char *key, *value;
  size_t key_length, value_length;
} mulib_avro_ocf_metadata_t;
typedef struct mulib_avro_ocf
{
  const unsigned char *data;
  size_t size, offset, metadata_count;
  mulib_avro_ocf_metadata_t *metadata;
  const unsigned char *schema;
  size_t schema_length;
  unsigned char sync[16];
  mulib_avro_ocf_codec codec;
} mulib_avro_ocf_t;
typedef struct mulib_avro_ocf_block
{
  uint64_t count;
  const unsigned char *data;
  size_t size; /* compressed bytes */
} mulib_avro_ocf_block_t;
/** Open header. Reader zero-initialized; input borrowed; metadata index owned.
 * Validate map blocks, unique keys, JSON schema syntax and supported codec.
 * A block must be advanced through next; open is not whole-file validation. */
int mulib_avro_ocf_open (const void *bytes, size_t length, size_t header_limit,
                         size_t metadata_limit, mulib_avro_ocf_t *reader);
void mulib_avro_ocf_close (mulib_avro_ocf_t *);
/** 1 next block, 0 exact EOF, -1 malformed/limited; cursor unchanged on error. */
int mulib_avro_ocf_next (mulib_avro_ocf_t *, uint64_t max_records,
                         size_t max_block_bytes, mulib_avro_ocf_block_t *out);
/** Append decoded block payload within limit (not object validation). */
int mulib_avro_ocf_decode (mulib_avro_ocf_codec, const mulib_avro_ocf_block_t *,
                           size_t limit, mulib_buffer_t *out);
/** Append OCF header with caller-supplied 16-byte sync marker. */
int mulib_avro_ocf_write_header (const char *schema_json, size_t schema_length,
                                 mulib_avro_ocf_codec, const unsigned char sync[16],
                                 mulib_buffer_t *out);
/** Append positive-count encoded block, optionally compressing with raw
 * deflate. Record semantics and count are the caller's responsibility. */
int mulib_avro_ocf_write_block (const void *records, size_t length, uint64_t count,
                                mulib_avro_ocf_codec, const unsigned char sync[16],
                                mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_AVRO_OCF) && !defined(MULIB_AVRO_OCF_IMPLEMENTED)
#define MULIB_AVRO_OCF_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include "mulib-varint.h"
#include "mulib-deflate.h"
#include "mulib-json.h"
#include "mulib-utf8.h"
static int
mulib_ocf_long_ (mulib_ct_cursor_ *c, int64_t *v)
{
  uint64_t x;
  size_t used;
  if (c->pos > c->n || !mulib_varint_decode (c->p + c->pos, c->n - c->pos, &x, &used))
    return 0;
  c->pos += used;
  *v = x & 1 ? -(int64_t)(x / 2) - 1 : (int64_t)(x / 2);
  return 1;
}
static int
mulib_ocf_bytes_ (mulib_ct_cursor_ *c, const unsigned char **bytes, size_t *n)
{
  int64_t x;
  if (!mulib_ocf_long_ (c, &x) || x < 0 || (uint64_t)x > SIZE_MAX) return 0;
  *n = (size_t)x;
  return mulib_ct_take_ (c, *n, bytes);
}
static int
mulib_ocf_schema_ (const void *p, size_t n)
{
  mulib_json_t *schema;
  mulib_json_type ty;
  if (!p || !n) return 0;
  schema = mulib_json_parse ((const char *)p, n, NULL);
  if (!schema) return 0;
  ty = mulib_json_typeof (schema);
  mulib_json_destroy (schema);
  return ty == MULIB_JSON_STRING || ty == MULIB_JSON_ARRAY || ty == MULIB_JSON_OBJECT;
}
void
mulib_avro_ocf_close (mulib_avro_ocf_t *r)
{
  if (r) { free (r->metadata); memset (r, 0, sizeof *r); }
}
static int
mulib_ocf_cmp_ (const void *a, const void *b)
{
  const mulib_avro_ocf_metadata_t *x = (const mulib_avro_ocf_metadata_t *)a;
  const mulib_avro_ocf_metadata_t *y = (const mulib_avro_ocf_metadata_t *)b;
  size_t m = x->key_length < y->key_length ? x->key_length : y->key_length;
  int k = memcmp (x->key, y->key, m);
  return k ? k : x->key_length < y->key_length ? -1 : x->key_length > y->key_length;
}
int
mulib_avro_ocf_open (const void *p, size_t n, size_t header_limit,
                     size_t metadata_limit, mulib_avro_ocf_t *out)
{
  mulib_avro_ocf_t r;
  mulib_ct_cursor_ c;
  size_t capacity = 0;
  const unsigned char *marker;
  memset (&r, 0, sizeof r);
  if (!p || !out || out->data || out->metadata || n < 4 || header_limit < 4
      || memcmp (p, "Obj\001", 4)) return 0;
  c.p = (const unsigned char *)p; c.n = n < header_limit ? n : header_limit; c.pos = 4;
  for (;;)
    {
      int64_t count, bytes;
      size_t block_end = c.n, before, want;
      int sized = 0;
      if (!mulib_ocf_long_ (&c, &count) || count == INT64_MIN) goto fail;
      if (!count) break;
      if (count < 0)
        {
          count = -count; sized = 1;
          if (!mulib_ocf_long_ (&c, &bytes) || bytes < 0 || (uint64_t)bytes > c.n - c.pos)
            goto fail;
          block_end = c.pos + (size_t)bytes;
        }
      if ((uint64_t)count > metadata_limit - r.metadata_count
          || (uint64_t)count > (block_end - c.pos) / 2) goto fail;
      want = r.metadata_count + (size_t)count;
      if (want > capacity)
        {
          size_t cap = capacity ? capacity : 4;
          void *q;
          while (cap < want)
            {
              if (cap > SIZE_MAX / 2) { cap = want; break; }
              cap *= 2;
            }
          if (cap > metadata_limit) cap = metadata_limit;
          if (cap > SIZE_MAX / sizeof *r.metadata) goto fail;
          q = realloc (r.metadata, cap * sizeof *r.metadata);
          if (!q) goto fail;
          r.metadata = (mulib_avro_ocf_metadata_t *)q; capacity = cap;
        }
      before = c.n; c.n = block_end;
      while (r.metadata_count < want)
        {
          mulib_avro_ocf_metadata_t *m = r.metadata + r.metadata_count;
          if (!mulib_ocf_bytes_ (&c, &m->key, &m->key_length)
              || !mulib_utf8_validate (m->key, m->key_length)
              || !mulib_ocf_bytes_ (&c, &m->value, &m->value_length)) goto fail;
          ++r.metadata_count;
        }
      /* For negative map blocks, the encoded byte count is authoritative.
         Positive blocks do not carry a byte count. */
      if (sized && c.pos != block_end) goto fail;
      c.n = before;
    }
  if (!r.metadata_count || !mulib_ct_take_ (&c, 16, &marker)) goto fail;
  qsort (r.metadata, r.metadata_count, sizeof *r.metadata, mulib_ocf_cmp_);
  for (size_t i = 0; i < r.metadata_count; ++i)
    {
      const mulib_avro_ocf_metadata_t *m = r.metadata + i;
      if (i && !mulib_ocf_cmp_ (m - 1, m)) goto fail;
      if (m->key_length == 11 && !memcmp (m->key, "avro.schema", 11))
        { r.schema = m->value; r.schema_length = m->value_length; }
      else if (m->key_length == 10 && !memcmp (m->key, "avro.codec", 10))
        {
          if (m->value_length == 4 && !memcmp (m->value, "null", 4)) r.codec = MULIB_AVRO_OCF_NULL;
          else if (m->value_length == 7 && !memcmp (m->value, "deflate", 7)) r.codec = MULIB_AVRO_OCF_DEFLATE;
          else goto fail;
        }
    }
  if (!mulib_ocf_schema_ (r.schema, r.schema_length)) goto fail;
  memcpy (r.sync, marker, 16);
  r.data = (const unsigned char *)p; r.size = n; r.offset = c.pos;
  *out = r;
  return 1;
fail:
  mulib_avro_ocf_close (&r);
  return 0;
}
int
mulib_avro_ocf_next (mulib_avro_ocf_t *r, uint64_t max_records,
                     size_t max_bytes, mulib_avro_ocf_block_t *out)
{
  mulib_ct_cursor_ c;
  mulib_avro_ocf_block_t b;
  int64_t count, n;
  const unsigned char *marker;
  if (!r || !r->data || !out || r->offset > r->size) return -1;
  if (r->offset == r->size) return 0;
  c.p = r->data; c.n = r->size; c.pos = r->offset;
  if (!mulib_ocf_long_ (&c, &count) || count <= 0 || (uint64_t)count > max_records
      || !mulib_ocf_long_ (&c, &n) || n < 0 || (uint64_t)n > max_bytes
      || !mulib_ct_take_ (&c, (size_t)n, &b.data) || !mulib_ct_take_ (&c, 16, &marker)
      || memcmp (marker, r->sync, 16)) return -1;
  b.count = (uint64_t)count; b.size = (size_t)n;
  *out = b;
  r->offset = c.pos;
  return 1;
}
int
mulib_avro_ocf_decode (mulib_avro_ocf_codec codec, const mulib_avro_ocf_block_t *b,
                       size_t limit, mulib_buffer_t *out)
{
  if (!b || !out || (!b->data && b->size)) return 0;
  if (codec == MULIB_AVRO_OCF_NULL)
    return b->size <= limit && mulib_buffer_append (out, b->data, b->size);
  if (codec == MULIB_AVRO_OCF_DEFLATE)
    return mulib_deflate_decode (b->data, b->size, limit, out) == MULIB_DEFLATE_OK;
  return 0;
}
static int
mulib_ocf_put_long_ (mulib_buffer_t *b, uint64_t x)
{
  unsigned char v[10];
  size_t n;
  if (x > INT64_MAX) return 0;
  n = mulib_varint_encode (x * 2, v);
  return mulib_buffer_append (b, v, n);
}
static int
mulib_ocf_put_bytes_ (mulib_buffer_t *b, const void *p, size_t n)
{ return mulib_ocf_put_long_ (b, n) && mulib_buffer_append (b, p, n); }
int
mulib_avro_ocf_write_header (const char *schema, size_t n,
                             mulib_avro_ocf_codec codec, const unsigned char sync[16],
                             mulib_buffer_t *out)
{
  mulib_buffer_t tmp;
  const char *name;
  int ok;
  if (!out || !sync || !mulib_ocf_schema_ (schema, n)
      || (codec != MULIB_AVRO_OCF_NULL && codec != MULIB_AVRO_OCF_DEFLATE)) return 0;
  name = codec == MULIB_AVRO_OCF_NULL ? "null" : "deflate";
  mulib_buffer_init (&tmp);
  ok = mulib_buffer_append (&tmp, "Obj\001", 4) && mulib_ocf_put_long_ (&tmp, 2)
    && mulib_ocf_put_bytes_ (&tmp, "avro.schema", 11) && mulib_ocf_put_bytes_ (&tmp, schema, n)
    && mulib_ocf_put_bytes_ (&tmp, "avro.codec", 10) && mulib_ocf_put_bytes_ (&tmp, name, strlen (name))
    && mulib_ocf_put_long_ (&tmp, 0) && mulib_buffer_append (&tmp, sync, 16)
    && mulib_buffer_append (out, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
int
mulib_avro_ocf_write_block (const void *records, size_t n, uint64_t count,
                            mulib_avro_ocf_codec codec, const unsigned char sync[16],
                            mulib_buffer_t *out)
{
  mulib_buffer_t tmp, data;
  int ok = 0;
  if (!out || !sync || (!records && n) || !count || count > INT64_MAX
      || (codec != MULIB_AVRO_OCF_NULL && codec != MULIB_AVRO_OCF_DEFLATE)) return 0;
  mulib_buffer_init (&tmp); mulib_buffer_init (&data);
  if (codec == MULIB_AVRO_OCF_DEFLATE)
    {
      if (mulib_deflate_encode (records, n, &data) != MULIB_DEFLATE_OK) goto done;
      records = data.data; n = data.length;
    }
  ok = mulib_ocf_put_long_ (&tmp, count) && mulib_ocf_put_bytes_ (&tmp, records, n)
    && mulib_buffer_append (&tmp, sync, 16) && mulib_buffer_append (out, tmp.data, tmp.length);
done:
  mulib_buffer_free (&tmp); mulib_buffer_free (&data);
  return ok;
}
#endif
