/** @file mulib-parquet.h
 * @brief Parquet plaintext footer/row-group/column/page metadata and PLAIN
 * required-column decoding. Define MULIB_IMPL_PARQUET, VARINT, CRC32 once.
 * No encrypted footers, compressed pages, dictionaries or level decoding.
 */
#ifndef MULIB_PARQUET_H
#define MULIB_PARQUET_H
#include "mulib-binfile.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_parquet
{
  mulib_binfile_t image, footer;
  uint64_t num_rows;
  unsigned version;
  size_t schema_elements, row_groups;
} mulib_parquet_t;
typedef struct mulib_parquet_row_group
{
  mulib_binfile_t metadata;
  uint64_t num_rows, total_byte_size;
  size_t column_count;
} mulib_parquet_row_group_t;
typedef struct mulib_parquet_column
{
  mulib_binfile_t metadata, path;
  unsigned type, codec;
  uint64_t num_values, total_uncompressed_size;
  size_t data_page_offset, first_page_offset, compressed_size;
} mulib_parquet_column_t;
typedef struct mulib_parquet_page
{
  mulib_binfile_t header, payload;
  unsigned type, encoding;
  size_t uncompressed_size, num_values;
  int has_crc;
  /* DATA_PAGE_V2 only. The level streams precede the value bytes. */
  size_t num_nulls, num_rows, definition_level_bytes, repetition_level_bytes;
  int values_compressed;
} mulib_parquet_page_t;
typedef struct mulib_parquet_plain
{
  mulib_binfile_t data;
  unsigned type;
  size_t value_count, fixed_bytes;
} mulib_parquet_plain_t;
/** Open plaintext PAR1 image; bounded footer size and Compact Protocol work.
 * Footer syntax/required top-level fields checked; subsequent metadata calls
 * validate subordinate known fields. Input remains borrowed. */
int mulib_parquet_open (const void *bytes, size_t length, size_t max_footer,
                        size_t max_values, mulib_parquet_t *out);
int mulib_parquet_row_group (const mulib_parquet_t *, size_t index,
                             size_t max_values, mulib_parquet_row_group_t *out);
/** Read in-file unencrypted column metadata. path is the encoded Compact
 * list of strings (it can be reflected with path_at). */
int mulib_parquet_column (const mulib_parquet_t *, const mulib_parquet_row_group_t *,
                          size_t index, size_t max_values, mulib_parquet_column_t *out);
int mulib_parquet_path_at (const mulib_parquet_column_t *, size_t index,
                           size_t max_values, mulib_binfile_t *out);
/** Read one page header and payload at cursor within an in-file column chunk.
 * CRC checked when present, no cursor advancement on error.
 * 1 next page, 0 exact end, -1 malformed/limited. */
int mulib_parquet_next_page (const mulib_parquet_t *, const mulib_parquet_column_t *,
                             size_t max_values, size_t *cursor, mulib_parquet_page_t *out);
/** Open a PLAIN DATA_PAGE v1 or v2 with uncompressed values in a required
 * non-repeated column.
 * max_definition_level/max_repetition_level are obtained from the caller's
 * schema analysis and must be 0. Physical type is from column metadata.
 * fixed_bytes required only for FIXED_LEN_BYTE_ARRAY. */
int mulib_parquet_plain_open (const mulib_parquet_page_t *, const mulib_parquet_column_t *,
                              unsigned max_definition_level, unsigned max_repetition_level,
                              size_t fixed_bytes, size_t max_values, mulib_parquet_plain_t *out);
int mulib_parquet_plain_bits (const mulib_parquet_plain_t *, size_t row, uint64_t *bits);
int mulib_parquet_plain_bytes (const mulib_parquet_plain_t *, size_t row, mulib_binfile_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PARQUET) && !defined(MULIB_PARQUET_IMPLEMENTED)
#define MULIB_PARQUET_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include "mulib-varint.h"
#include "mulib-crc32.h"
typedef struct mulib_pq_field_
{
  unsigned id, type;
  int64_t integer;
  mulib_binfile_t encoded;
} mulib_pq_field_;
/* Compact protocol types: STOP, true, false, byte, I16/I32/I64, double,
   binary, list, set, map, struct. Boolean field types encode the value. */
static int
mulib_pq_var_ (mulib_ct_cursor_ *c, uint64_t *v)
{
  size_t used;
  if (c->pos > c->n || !mulib_varint_decode (c->p + c->pos, c->n - c->pos, v, &used)) return 0;
  c->pos += used;
  return 1;
}
static int64_t
mulib_pq_zig_ (uint64_t x)
{ return x & 1 ? -(int64_t)(x / 2) - 1 : (int64_t)(x / 2); }
static int
mulib_pq_list_ (mulib_ct_cursor_ *c, unsigned *ty, size_t *count)
{
  uint64_t h, n;
  if (!mulib_ct_uint_ (c, 1, 0, &h)) return 0;
  *ty = (unsigned)h & 15u; n = h >> 4;
  if (*ty == 0 || *ty > 12 || (n == 15 && !mulib_pq_var_ (c, &n)) || n > SIZE_MAX) return 0;
  *count = (size_t)n;
  return 1;
}
static int mulib_pq_skip_ (mulib_ct_cursor_ *, unsigned, int, size_t *, unsigned, int64_t *);
static int
mulib_pq_field_read_ (mulib_ct_cursor_ *c, unsigned *previous, size_t *budget,
                      unsigned depth, mulib_pq_field_ *f)
{
  uint64_t h, v;
  int64_t id;
  size_t start;
  memset (f, 0, sizeof *f);
  if (!mulib_ct_uint_ (c, 1, 0, &h)) return -1;
  if (!h) return 0;
  f->type = (unsigned)h & 15u;
  if (!f->type || f->type > 12) return -1;
  if (h >> 4) id = (int64_t)*previous + (int64_t)(h >> 4);
  else
    {
      if (!mulib_pq_var_ (c, &v)) return -1;
      id = mulib_pq_zig_ (v);
    }
  if (id <= 0 || id > INT16_MAX) return -1;
  f->id = *previous = (unsigned)id;
  start = c->pos;
  if (!mulib_pq_skip_ (c, f->type, 0, budget, depth, &f->integer)) return -1;
  f->encoded.data = c->p + start; f->encoded.size = c->pos - start;
  return 1;
}
static int
mulib_pq_skip_ (mulib_ct_cursor_ *c, unsigned type, int collection,
                size_t *budget, unsigned depth, int64_t *val)
{
  uint64_t x;
  size_t n;
  unsigned t, prev;
  mulib_pq_field_ f;
  if (!*budget || depth > 64) return 0;
  --*budget;
  switch (type)
    {
    case 1: case 2:
      if (!collection) { *val = type == 1; return 1; }
      if (!mulib_ct_uint_ (c, 1, 0, &x) || (x != 1 && x != 2)) return 0;
      *val = x == 1; return 1;
    case 3:
      if (!mulib_ct_uint_ (c, 1, 0, &x)) return 0;
      *val = x >= 128 ? (int64_t)x - 256 : (int64_t)x; return 1;
    case 4: case 5: case 6:
      if (!mulib_pq_var_ (c, &x)) return 0;
      *val = mulib_pq_zig_ (x);
      return type == 6 || (type == 5 && *val >= INT32_MIN && *val <= INT32_MAX)
        || (type == 4 && *val >= INT16_MIN && *val <= INT16_MAX);
    case 7: return mulib_ct_take_ (c, 8, NULL);
    case 8:
      return mulib_pq_var_ (c, &x) && x <= INT32_MAX && mulib_ct_take_ (c, (size_t)x, NULL);
    case 9: case 10:
      if (!mulib_pq_list_ (c, &t, &n) || n > *budget) return 0;
      for (size_t i = 0; i < n; ++i)
        if (!mulib_pq_skip_ (c, t, 1, budget, depth + 1, val)) return 0;
      return 1;
    case 11:
      if (!mulib_pq_var_ (c, &x) || x > *budget / 2 || x > SIZE_MAX) return 0;
      if (!x) return 1;
      n = (size_t)x;
      if (!mulib_ct_uint_ (c, 1, 0, &x) || !(x >> 4) || (x >> 4) > 12
          || !(x & 15) || (x & 15) > 12) return 0;
      for (size_t i = 0; i < n; ++i)
        if (!mulib_pq_skip_ (c, (unsigned)x >> 4, 1, budget, depth + 1, val)
            || !mulib_pq_skip_ (c, (unsigned)x & 15, 1, budget, depth + 1, val)) return 0;
      return 1;
    case 12:
      prev = 0;
      for (;;)
        {
          int rc = mulib_pq_field_read_ (c, &prev, budget, depth + 1, &f);
          if (rc <= 0) return rc == 0;
        }
    default: return 0;
    }
}
#define MULIB_PQ_FIELDS_ 32
static int
mulib_pq_struct_ (mulib_ct_cursor_ *c, size_t *budget, mulib_pq_field_ *f)
{
  unsigned prev = 0;
  memset (f, 0, MULIB_PQ_FIELDS_ * sizeof *f);
  for (;;)
    {
      mulib_pq_field_ item;
      int rc = mulib_pq_field_read_ (c, &prev, budget, 0, &item);
      if (rc <= 0) return rc == 0;
      if (item.id < MULIB_PQ_FIELDS_)
        {
          if (f[item.id].type) return 0;
          f[item.id] = item;
        }
    }
}
static int
mulib_pq_fields_ (mulib_binfile_t span, size_t *budget, mulib_pq_field_ *fields)
{
  mulib_ct_cursor_ c;
  c.p = span.data; c.n = span.size; c.pos = 0;
  return mulib_pq_struct_ (&c, budget, fields) && c.pos == c.n;
}
static int
mulib_pq_nonneg_ (mulib_pq_field_ f, unsigned type, uint64_t *out)
{
  if (f.type != type || f.integer < 0) return 0;
  *out = (uint64_t)f.integer;
  return 1;
}
static int
mulib_pq_list_count_ (mulib_binfile_t span, unsigned type, size_t *count)
{
  mulib_ct_cursor_ c;
  unsigned t;
  c.p = span.data; c.n = span.size; c.pos = 0;
  return mulib_pq_list_ (&c, &t, count) && t == type;
}
static int
mulib_pq_list_item_ (mulib_binfile_t span, unsigned type, size_t index,
                     size_t *budget, mulib_binfile_t *out)
{
  mulib_ct_cursor_ c;
  unsigned t;
  size_t n, start;
  int64_t unused;
  c.p = span.data; c.n = span.size; c.pos = 0;
  if (!mulib_pq_list_ (&c, &t, &n) || t != type || index >= n) return 0;
  for (size_t i = 0; i <= index; ++i)
    {
      start = c.pos;
      if (!mulib_pq_skip_ (&c, type, 1, budget, 0, &unused)) return 0;
    }
  out->data = c.p + start; out->size = c.pos - start;
  return 1;
}
int
mulib_parquet_open (const void *bytes, size_t n, size_t max_footer,
                    size_t max_values, mulib_parquet_t *out)
{
  const unsigned char *p = (const unsigned char *)bytes;
  mulib_parquet_t f;
  mulib_pq_field_ fields[MULIB_PQ_FIELDS_];
  uint64_t len, version;
  if (!p || !out || n < 12 || memcmp (p, "PAR1", 4) || memcmp (p + n - 4, "PAR1", 4)) return 0;
  len = mulib_ct_load_ (p + n - 8, 4, 0);
  if (!len || len > max_footer || len > n - 12) return 0;
  f.image.data = p; f.image.size = n;
  f.footer.data = p + n - 8 - (size_t)len; f.footer.size = (size_t)len;
  if (!mulib_pq_fields_ (f.footer, &max_values, fields)
      || !mulib_pq_nonneg_ (fields[1], 5, &version) || !version || version > 2
      || fields[2].type != 9 || !mulib_pq_list_count_ (fields[2].encoded, 12, &f.schema_elements)
      || !f.schema_elements || !mulib_pq_nonneg_ (fields[3], 6, &f.num_rows)
      || fields[4].type != 9 || !mulib_pq_list_count_ (fields[4].encoded, 12, &f.row_groups)
      || fields[8].type || fields[9].type) return 0; /* encrypted footer fields */
  f.version = (unsigned)version;
  *out = f;
  return 1;
}
int
mulib_parquet_row_group (const mulib_parquet_t *file, size_t i,
                         size_t max_values, mulib_parquet_row_group_t *out)
{
  mulib_parquet_row_group_t r;
  mulib_pq_field_ f[MULIB_PQ_FIELDS_];
  if (!file || !out || i >= file->row_groups
      || !mulib_pq_fields_ (file->footer, &max_values, f)
      || !mulib_pq_list_item_ (f[4].encoded, 12, i, &max_values, &r.metadata)
      || !mulib_pq_fields_ (r.metadata, &max_values, f)
      || f[1].type != 9 || !mulib_pq_list_count_ (f[1].encoded, 12, &r.column_count)
      || !mulib_pq_nonneg_ (f[2], 6, &r.total_byte_size)
      || !mulib_pq_nonneg_ (f[3], 6, &r.num_rows) || r.num_rows > file->num_rows) return 0;
  *out = r;
  return 1;
}
int
mulib_parquet_column (const mulib_parquet_t *file, const mulib_parquet_row_group_t *r,
                      size_t i, size_t max_values, mulib_parquet_column_t *out)
{
  mulib_parquet_column_t c;
  mulib_pq_field_ f[MULIB_PQ_FIELDS_];
  size_t path_count, footer;
  uint64_t type, codec, start, data, size;
  if (!file || !r || !out || i >= r->column_count
      || !mulib_pq_fields_ (r->metadata, &max_values, f) || f[1].type != 9
      || !mulib_pq_list_item_ (f[1].encoded, 12, i, &max_values, &c.metadata)
      || !mulib_pq_fields_ (c.metadata, &max_values, f)
      || f[1].type || f[8].type || f[9].type || f[3].type != 12
      || !mulib_pq_fields_ (f[3].encoded, &max_values, f)
      || !mulib_pq_nonneg_ (f[1], 5, &type) || type > 7
      || f[2].type != 9 || !mulib_pq_list_count_ (f[2].encoded, 5, &path_count)
      || f[3].type != 9 || !mulib_pq_list_count_ (f[3].encoded, 8, &path_count) || !path_count
      || !mulib_pq_nonneg_ (f[4], 5, &codec) || codec > UINT32_MAX
      || !mulib_pq_nonneg_ (f[5], 6, &c.num_values)
      || !mulib_pq_nonneg_ (f[6], 6, &c.total_uncompressed_size)
      || !mulib_pq_nonneg_ (f[7], 6, &size)
      || !mulib_pq_nonneg_ (f[9], 6, &data)) return 0;
  start = data;
  if (f[11].type && (!mulib_pq_nonneg_ (f[11], 6, &start) || start > data)) return 0;
  footer = (size_t)(file->footer.data - file->image.data);
  if (start < 4 || start > footer || data > footer || size > footer - (size_t)start
      || data - start > size) return 0;
  c.path = f[3].encoded;
  c.type = (unsigned)type; c.codec = (unsigned)codec;
  c.first_page_offset = (size_t)start; c.data_page_offset = (size_t)data;
  c.compressed_size = (size_t)size;
  *out = c;
  return 1;
}
int
mulib_parquet_path_at (const mulib_parquet_column_t *c, size_t i,
                       size_t max_values, mulib_binfile_t *out)
{
  mulib_binfile_t s;
  mulib_ct_cursor_ p;
  uint64_t n;
  if (!c || !out || !mulib_pq_list_item_ (c->path, 8, i, &max_values, &s)) return 0;
  p.p = s.data; p.n = s.size; p.pos = 0;
  if (!mulib_pq_var_ (&p, &n) || n != p.n - p.pos) return 0;
  out->data = p.p + p.pos; out->size = (size_t)n;
  return 1;
}
int
mulib_parquet_next_page (const mulib_parquet_t *file, const mulib_parquet_column_t *col,
                         size_t max_values, size_t *cursor, mulib_parquet_page_t *out)
{
  mulib_ct_cursor_ c;
  mulib_parquet_page_t page;
  mulib_pq_field_ f[MULIB_PQ_FIELDS_];
  uint64_t type, unc, compressed, vals, encoding;
  size_t end, pos, hdr;
  memset (&page, 0, sizeof page);
  if (!file || !col || !out || !cursor || !file->image.data
      || !mulib_ct_add_ (col->first_page_offset, col->compressed_size, &end)
      || end > file->image.size || (pos = *cursor) < col->first_page_offset || pos > end) return -1;
  if (pos == end) return 0;
  c.p = file->image.data; c.n = end; c.pos = pos;
  if (!mulib_pq_struct_ (&c, &max_values, f)
      || !mulib_pq_nonneg_ (f[1], 5, &type) || type > 3
      || !mulib_pq_nonneg_ (f[2], 5, &unc) || !mulib_pq_nonneg_ (f[3], 5, &compressed)
      || compressed > end - c.pos) return -1;
  hdr = c.pos - pos;
  page.header.data = c.p + pos; page.header.size = hdr;
  page.payload.data = c.p + c.pos; page.payload.size = (size_t)compressed;
  page.uncompressed_size = (size_t)unc; page.type = (unsigned)type;
  if (f[4].type)
    {
      if (f[4].type != 5 || mulib_crc32 (page.payload.data, page.payload.size) != (uint32_t)f[4].integer) return -1;
      page.has_crc = 1;
    }
  if (type == 0 || type == 2 || type == 3)
    {
      unsigned h = type == 0 ? 5 : type == 2 ? 7 : 8;
      if (f[h].type != 12 || !mulib_pq_fields_ (f[h].encoded, &max_values, f)
          || !mulib_pq_nonneg_ (f[1], 5, &vals)
          || !mulib_pq_nonneg_ (f[type == 3 ? 4 : 2], 5, &encoding)) return -1;
      page.num_values = (size_t)vals; page.encoding = (unsigned)encoding;
      if (type == 3)
        {
          uint64_t nulls, rows, def, rep;
          if (!mulib_pq_nonneg_ (f[2], 5, &nulls) || nulls > vals
              || !mulib_pq_nonneg_ (f[3], 5, &rows)
              || !mulib_pq_nonneg_ (f[5], 5, &def)
              || !mulib_pq_nonneg_ (f[6], 5, &rep)
              || def + rep > compressed || def + rep > unc
              || (f[7].type && f[7].type != 1 && f[7].type != 2)) return -1;
          page.num_nulls = (size_t)nulls; page.num_rows = (size_t)rows;
          page.definition_level_bytes = (size_t)def;
          page.repetition_level_bytes = (size_t)rep;
          page.values_compressed = col->codec != 0 && f[7].type != 2;
          if (!page.values_compressed && compressed != unc) return -1;
        }
    }
  *cursor = c.pos + page.payload.size; *out = page;
  return 1;
}
int
mulib_parquet_plain_open (const mulib_parquet_page_t *p, const mulib_parquet_column_t *col,
                          unsigned def, unsigned rep, size_t fixed,
                          size_t max_values, mulib_parquet_plain_t *out)
{
  mulib_parquet_plain_t r;
  size_t want;
  if (!p || !col || !out || def || rep || p->encoding
      || p->payload.size != p->uncompressed_size || p->num_values > max_values) return 0;
  if (p->type == 3)
    {
      if (p->values_compressed || p->num_nulls || p->num_rows != p->num_values
          || p->definition_level_bytes || p->repetition_level_bytes) return 0;
    }
  else if (p->type || col->codec) return 0;
  r.type = col->type; r.value_count = p->num_values; r.data = p->payload; r.fixed_bytes = 0;
  switch (r.type)
    {
    case 0: want = r.value_count / 8 + (r.value_count % 8 != 0); break;
    case 1: case 4: if (!mulib_ct_mul_ (r.value_count, 4, &want)) return 0; break;
    case 2: case 5: if (!mulib_ct_mul_ (r.value_count, 8, &want)) return 0; break;
    case 3: if (!mulib_ct_mul_ (r.value_count, 12, &want)) return 0; r.fixed_bytes = 12; break;
    case 6:
      {
        mulib_ct_cursor_ c;
        uint64_t len;
        c.p = r.data.data; c.n = r.data.size; c.pos = 0;
        for (size_t i = 0; i < r.value_count; ++i)
          if (!mulib_ct_uint_ (&c, 4, 0, &len) || !mulib_ct_take_ (&c, (size_t)len, NULL)) return 0;
        want = c.pos;
        break;
      }
    case 7:
      if (!fixed || !mulib_ct_mul_ (r.value_count, fixed, &want)) return 0;
      r.fixed_bytes = fixed; break;
    default: return 0;
    }
  if (want != r.data.size) return 0;
  *out = r;
  return 1;
}
int
mulib_parquet_plain_bits (const mulib_parquet_plain_t *r, size_t row, uint64_t *bits)
{
  unsigned w;
  if (!r || !bits || row >= r->value_count) return 0;
  if (!r->type) { *bits = (r->data.data[row / 8] >> (row % 8)) & 1; return 1; }
  w = r->type == 1 || r->type == 4 ? 4 : r->type == 2 || r->type == 5 ? 8 : 0;
  if (!w) return 0;
  *bits = mulib_ct_load_ (r->data.data + row * w, w, 0);
  return 1;
}
int
mulib_parquet_plain_bytes (const mulib_parquet_plain_t *r, size_t row, mulib_binfile_t *out)
{
  mulib_ct_cursor_ c;
  uint64_t len;
  const unsigned char *p;
  if (!r || !out || row >= r->value_count) return 0;
  if (r->fixed_bytes)
    { out->data = r->data.data + row * r->fixed_bytes; out->size = r->fixed_bytes; return 1; }
  if (r->type != 6) return 0;
  c.p = r->data.data; c.n = r->data.size; c.pos = 0;
  for (size_t i = 0; i <= row; ++i)
    if (!mulib_ct_uint_ (&c, 4, 0, &len) || !mulib_ct_take_ (&c, (size_t)len, &p)) return 0;
  out->data = p; out->size = (size_t)len;
  return 1;
}
#endif
