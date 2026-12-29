/** @file mulib-arrowipc.h
 * @brief Apache Arrow IPC stream/file envelopes, record-batch buffers and
 * validated flat primitive column views. Define MULIB_IMPL_ARROWIPC,
 * FLATBUFFERS, BYCUTILS and UTF8 once.
 */
#ifndef MULIB_ARROWIPC_H
#define MULIB_ARROWIPC_H
#include "mulib-flatbuffers.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_arrowipc_kind
{
  MULIB_ARROWIPC_SCHEMA = 1, MULIB_ARROWIPC_DICTIONARY = 2,
  MULIB_ARROWIPC_RECORD_BATCH = 3, MULIB_ARROWIPC_TENSOR = 4,
  MULIB_ARROWIPC_SPARSE_TENSOR = 5
} mulib_arrowipc_kind;
typedef struct mulib_arrowipc_message
{
  unsigned version, kind;
  mulib_flatbuffers_table_t header;
  mulib_binfile_t metadata, body;
  size_t prefix_size, frame_size;
} mulib_arrowipc_message_t;
typedef struct mulib_arrowipc_file
{
  mulib_binfile_t image;
  mulib_flatbuffers_table_t footer, schema;
  size_t version, footer_offset, n_dictionaries, n_batches;
} mulib_arrowipc_file_t;
typedef struct mulib_arrowipc_field
{
  mulib_binfile_t name;
  unsigned kind; /* Arrow Type union code */
  unsigned bit_width, is_signed, nullable, big_endian;
} mulib_arrowipc_field_t;
typedef struct mulib_arrowipc_column
{
  mulib_arrowipc_field_t field;
  size_t length, null_count;
  mulib_binfile_t validity, data, offsets;
} mulib_arrowipc_column_t;
/** Read frame from stream starting at *cursor. 1 = message; 0 = end marker
 * or exact EOF; -1 = malformed/truncated/limited. No cursor change on error.
 * Validates metadata root and body span, not all nested message semantics. */
int mulib_arrowipc_next (const void *bytes, size_t length, size_t max_metadata,
                         size_t max_body, size_t *cursor, mulib_arrowipc_message_t *out);
/** Read Arrow IPC file (including Feather v2); validates footer and block
 * framing. Max messages bounds footer vector traversal. Borrow input. */
int mulib_arrowipc_open_file (const void *bytes, size_t length, size_t max_metadata,
                              size_t max_messages, mulib_arrowipc_file_t *out);
/** Access record-batch or dictionary message by footer index. */
int mulib_arrowipc_file_message (const mulib_arrowipc_file_t *, int dictionary,
                                 size_t index, mulib_arrowipc_message_t *out);
/** Schema field count; return 1 success, 0 malformed. */
int mulib_arrowipc_schema_count (const mulib_flatbuffers_table_t *schema, size_t *count);
/** Flat non-dictionary primitive field only: null, int, float, bool, binary,
 * utf8, fixed-size binary, large binary/utf8. No nested or extension types. */
int mulib_arrowipc_schema_field (const mulib_flatbuffers_table_t *schema, size_t index,
                                 mulib_arrowipc_field_t *out);
/** Validate record layout and access one column in an uncompressed,
 * nonnested primitive schema. All nodes/buffers accounted for; byte and
 * validity bitmaps checked; UTF8 strings validated. max_fields/max_rows
 * bound work. Only Arrow metadata V5 (code 4) accepted for this operation. */
int mulib_arrowipc_column (const mulib_flatbuffers_table_t *schema,
                           const mulib_arrowipc_message_t *batch, size_t index,
                           size_t max_fields, size_t max_rows,
                           mulib_arrowipc_column_t *out);
/** Read numeric raw bits or boolean. Returns 1 value, 0 null, -1 bad index
 * or wrong type. Null-type columns return 0 for in-range rows.
 * Integer sign interpretation and FP decoding left to caller. */
int mulib_arrowipc_value_bits (const mulib_arrowipc_column_t *, size_t row, uint64_t *bits);
/** Read binary (including fixed-size) or UTF8 cell, borrowed.
 * 1 value, 0 null, -1 invalid. Null-type columns return 0 for in-range rows. */
int mulib_arrowipc_value_bytes (const mulib_arrowipc_column_t *, size_t row,
                                mulib_binfile_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ARROWIPC) && !defined(MULIB_ARROWIPC_IMPLEMENTED)
#define MULIB_ARROWIPC_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include "mulib-utf8.h"
static int
mulib_arrowipc_field_ (const mulib_flatbuffers_table_t *t, unsigned id,
                      unsigned width, size_t *pos)
{
  size_t slot = 4 + 2 * (size_t)id, off;
  if (!t || !t->file.data || t->vtable > t->file.size
      || t->vtable_size > t->file.size - t->vtable || t->table > t->file.size
      || t->object_size > t->file.size - t->table)
    return -1;
  if (slot > t->vtable_size || 2 > t->vtable_size - slot) return 0;
  off = (size_t)mulib_ct_load_ (t->file.data + t->vtable + slot, 2, 0);
  if (!off) return 0;
  if (off < 4 || width > t->object_size || off > t->object_size - width) return -1;
  *pos = t->table + off;
  return 1;
}
static int
mulib_arrowipc_scalar_ (const mulib_flatbuffers_table_t *t, unsigned id,
                       unsigned w, uint64_t default_value, uint64_t *v)
{
  size_t p;
  int k = mulib_arrowipc_field_ (t, id, w, &p);
  if (k < 0) return 0;
  *v = k ? mulib_ct_load_ (t->file.data + p, w, 0) : default_value;
  return 1;
}
static int
mulib_arrowipc_indirect_ (const mulib_flatbuffers_table_t *t, size_t pos, size_t *out)
{
  uint64_t off;
  if (pos > t->file.size || 4 > t->file.size - pos) return 0;
  off = mulib_ct_load_ (t->file.data + pos, 4, 0);
  if (off < 4 || off > t->file.size - pos) return 0;
  *out = pos + (size_t)off;
  return 1;
}
static int
mulib_arrowipc_table_ (const mulib_flatbuffers_table_t *t, unsigned id,
                       mulib_flatbuffers_table_t *out)
{
  size_t pos;
  return mulib_arrowipc_field_ (t, id, 4, &pos) == 1
    && mulib_arrowipc_indirect_ (t, pos, &pos)
    && mulib_flatbuffers_table (t->file.data, t->file.size, pos, out);
}
/* Absent vectors are represented as count zero; malformed offsets fail. */
static int
mulib_arrowipc_vec_ (const mulib_flatbuffers_table_t *t, unsigned id,
                     size_t width, size_t *pos, size_t *count)
{
  size_t p;
  int k = mulib_arrowipc_field_ (t, id, 4, &p);
  if (k < 0) return 0;
  if (!k) { *pos = *count = 0; return 1; }
  if (!mulib_arrowipc_indirect_ (t, p, &p) || p > t->file.size
      || 4 > t->file.size - p || !width) return 0;
  *count = (size_t)mulib_ct_load_ (t->file.data + p, 4, 0);
  p += 4;
  if (*count > (t->file.size - p) / width) return 0;
  *pos = p;
  return 1;
}
int
mulib_arrowipc_next (const void *bytes, size_t n, size_t max_metadata,
                     size_t max_body, size_t *cursor, mulib_arrowipc_message_t *out)
{
  const unsigned char *p = (const unsigned char *)bytes;
  mulib_arrowipc_message_t m;
  mulib_flatbuffers_table_t root;
  size_t start, pos, len;
  uint64_t raw, version, kind, body;
  if ((!p && n) || !cursor || !out || (start = *cursor) > n) return -1;
  if (start == n) return 0;
  if (4 > n - start) return -1;
  pos = start;
  raw = mulib_ct_load_ (p + pos, 4, 0); pos += 4;
  if (raw == UINT32_MAX)
    {
      if (4 > n - pos) return -1;
      raw = mulib_ct_load_ (p + pos, 4, 0); pos += 4;
    }
  if (!raw) { *cursor = pos; return 0; }
  if (raw > INT32_MAX || raw > max_metadata || raw > n - pos
      || (pos - start + (size_t)raw) % 8) return -1;
  len = (size_t)raw;
  if (!mulib_flatbuffers_root (p + pos, len, &root)
      || !mulib_arrowipc_scalar_ (&root, 0, 2, 0, &version) || version > 4
      || !mulib_arrowipc_scalar_ (&root, 1, 1, 0, &kind) || !kind || kind > 5
      || !mulib_arrowipc_scalar_ (&root, 3, 8, 0, &body) || body > INT64_MAX
      || body > max_body || body > n - pos - len || body % 8
      || !mulib_arrowipc_table_ (&root, 2, &m.header)) return -1;
  m.version = (unsigned)version; m.kind = (unsigned)kind;
  m.prefix_size = pos - start;
  m.metadata.data = p + pos; m.metadata.size = len;
  m.body.data = p + pos + len; m.body.size = (size_t)body;
  pos += len + (size_t)body;
  m.frame_size = pos - start;
  *out = m; *cursor = pos;
  return 1;
}
int
mulib_arrowipc_file_message (const mulib_arrowipc_file_t *f, int dictionary,
                             size_t i, mulib_arrowipc_message_t *out)
{
  size_t pos, count, off, end;
  const unsigned char *b;
  uint64_t raw, meta, body;
  mulib_arrowipc_message_t m;
  if (!f || !out || !f->image.data
      || !mulib_arrowipc_vec_ (&f->footer, dictionary ? 2 : 3, 24, &pos, &count)
      || i >= count) return 0;
  b = f->footer.file.data + pos + i * 24;
  raw = mulib_ct_load_ (b, 8, 0); meta = mulib_ct_load_ (b + 8, 4, 0); body = mulib_ct_load_ (b + 16, 8, 0);
  if (raw < 8 || raw > f->footer_offset || raw % 8 || meta > INT32_MAX || body > INT64_MAX
      || meta > f->footer_offset - (size_t)raw || body > f->footer_offset - (size_t)raw - (size_t)meta)
    return 0;
  off = (size_t)raw; end = off + (size_t)meta + (size_t)body;
  if (mulib_arrowipc_next (f->image.data, end, (size_t)meta, (size_t)body, &off, &m) != 1
      || off != end || m.prefix_size + m.metadata.size != meta || m.body.size != body
      || m.version != f->version || m.kind != (dictionary ? MULIB_ARROWIPC_DICTIONARY : MULIB_ARROWIPC_RECORD_BATCH)) return 0;
  *out = m;
  return 1;
}
int
mulib_arrowipc_open_file (const void *bytes, size_t n, size_t max_metadata,
                          size_t max_messages, mulib_arrowipc_file_t *out)
{
  const unsigned char *p = (const unsigned char *)bytes;
  mulib_arrowipc_file_t f;
  mulib_arrowipc_message_t message;
  uint64_t len, version;
  size_t pos;
  if (!p || !out || n < 18 || memcmp (p, "ARROW1", 6) || p[6] || p[7]
      || memcmp (p + n - 6, "ARROW1", 6)) return 0;
  len = mulib_ct_load_ (p + n - 10, 4, 0);
  if (!len || len > INT32_MAX || len > max_metadata || len > n - 18) return 0;
  f.footer_offset = n - 10 - (size_t)len;
  f.image.data = p; f.image.size = n;
  if (!mulib_flatbuffers_root (p + f.footer_offset, (size_t)len, &f.footer)
      || !mulib_arrowipc_scalar_ (&f.footer, 0, 2, 0, &version) || version > 4
      || !mulib_arrowipc_table_ (&f.footer, 1, &f.schema)
      || !mulib_arrowipc_vec_ (&f.footer, 2, 24, &pos, &f.n_dictionaries)
      || !mulib_arrowipc_vec_ (&f.footer, 3, 24, &pos, &f.n_batches)
      || f.n_dictionaries > max_messages || f.n_batches > max_messages - f.n_dictionaries) return 0;
  f.version = (size_t)version;
  pos = 8;
  if (mulib_arrowipc_next (p, f.footer_offset, max_metadata, 0, &pos, &message) != 1
      || message.kind != MULIB_ARROWIPC_SCHEMA || message.version != version) return 0;
  /* Each vector is chronological; reject overlaps within each. Files use
     dictionary messages before referencing data; interleaving is permitted.
     Check overlap across the two sorted sequences with a linear merge. */
  {
    size_t i = 0, j = 0, prev = pos, aoff = 0, boff = 0;
    mulib_arrowipc_message_t a, b;
    int have_a = 0, have_b = 0;
    while (i < f.n_dictionaries || j < f.n_batches)
      {
        if (!have_a && i < f.n_dictionaries)
          {
            if (!mulib_arrowipc_file_message (&f, 1, i, &a)) return 0;
            aoff = (size_t)(a.metadata.data - p) - a.prefix_size;
            have_a = 1;
          }
        if (!have_b && j < f.n_batches)
          {
            if (!mulib_arrowipc_file_message (&f, 0, j, &b)) return 0;
            boff = (size_t)(b.metadata.data - p) - b.prefix_size;
            have_b = 1;
          }
        if (have_a && (!have_b || aoff <= boff))
          { if (aoff < prev || a.metadata.size > max_metadata) return 0;
            prev = aoff + a.frame_size; ++i; have_a = 0; }
        else
          { if (boff < prev || b.metadata.size > max_metadata) return 0;
            prev = boff + b.frame_size; ++j; have_b = 0; }
      }
  }
  /* Empty files may omit all record batches; a schema message is still
     mandatory. Footer schema is the authoritative file schema. */
  *out = f;
  return 1;
}
int
mulib_arrowipc_schema_count (const mulib_flatbuffers_table_t *t, size_t *count)
{
  size_t pos;
  return count && mulib_arrowipc_vec_ (t, 1, 4, &pos, count);
}
int
mulib_arrowipc_schema_field (const mulib_flatbuffers_table_t *schema, size_t i,
                              mulib_arrowipc_field_t *out)
{
  mulib_arrowipc_field_t f;
  mulib_flatbuffers_table_t t, kind;
  size_t pos, count, unused;
  uint64_t raw, be;
  memset (&f, 0, sizeof f);
  if (!out || !mulib_arrowipc_scalar_ (schema, 0, 2, 0, &be) || be > 1
      || !mulib_arrowipc_vec_ (schema, 1, 4, &pos, &count) || i >= count
      || !mulib_arrowipc_indirect_ (schema, pos + i * 4, &pos)
      || !mulib_flatbuffers_table (schema->file.data, schema->file.size, pos, &t)
      || !mulib_flatbuffers_string (&t, 0, &f.name)
      || !mulib_utf8_validate (f.name.data, f.name.size)
      || !mulib_arrowipc_scalar_ (&t, 1, 1, 0, &raw) || raw > 1) return 0;
  f.nullable = (unsigned)raw; f.big_endian = (unsigned)be;
  if (!mulib_arrowipc_scalar_ (&t, 2, 1, 0, &raw) || !mulib_arrowipc_table_ (&t, 3, &kind)
      || mulib_arrowipc_field_ (&t, 4, 4, &unused) != 0
      || !mulib_arrowipc_vec_ (&t, 5, 4, &pos, &count) || count) return 0;
  /* Ignore no extension metadata: an extension may alter the logical type.
     Reject any custom field metadata rather than misrepresent semantics. */
  if (!mulib_arrowipc_vec_ (&t, 6, 4, &pos, &count) || count) return 0;
  f.kind = (unsigned)raw;
  switch (f.kind)
    {
    case 1: break;
    case 2:
      if (!mulib_arrowipc_scalar_ (&kind, 0, 4, 0, &raw)
          || (raw != 8 && raw != 16 && raw != 32 && raw != 64)) return 0;
      f.bit_width = (unsigned)raw;
      if (!mulib_arrowipc_scalar_ (&kind, 1, 1, 0, &raw) || raw > 1) return 0;
      f.is_signed = (unsigned)raw; break;
    case 3:
      if (!mulib_arrowipc_scalar_ (&kind, 0, 2, 0, &raw) || raw > 2) return 0;
      f.bit_width = 16u << raw; break;
    case 4: case 5: f.bit_width = 32; break;
    case 6: f.bit_width = 1; break;
    case 15:
      if (!mulib_arrowipc_scalar_ (&kind, 0, 4, 0, &raw)
          || raw > INT32_MAX || raw > UINT_MAX / 8) return 0;
      f.bit_width = (unsigned)raw * 8; break;
    case 19: case 20: f.bit_width = 64; break;
    default: return 0;
    }
  *out = f;
  return 1;
}
static int
mulib_arrowipc_buffer_ (const mulib_arrowipc_message_t *m, size_t pos,
                         size_t i, mulib_binfile_t *span, size_t *end)
{
  const unsigned char *p = m->header.file.data + pos + i * 16;
  uint64_t off = mulib_ct_load_ (p, 8, 0), len = mulib_ct_load_ (p + 8, 8, 0);
  if (off > m->body.size || off % 8 || len > m->body.size - (size_t)off
      || (len && off < *end)) return 0;
  span->data = m->body.data + (size_t)off; span->size = (size_t)len;
  if (len) *end = (size_t)off + (size_t)len;
  return 1;
}
static int
mulib_arrowipc_binary_ (unsigned kind)
{ return kind == 4 || kind == 5 || kind == 19 || kind == 20; }
static int
mulib_arrowipc_valid_ (const mulib_arrowipc_column_t *c, size_t row)
{ return !c->validity.size || ((c->validity.data[row / 8] >> (row % 8)) & 1); }
static int
mulib_arrowipc_col_validate_ (const mulib_arrowipc_column_t *c)
{
  size_t bitmap = c->length / 8 + (c->length % 8 != 0), n, nulls = 0;
  if (c->validity.size < bitmap && (c->validity.size || c->null_count)) return 0;
  if (c->validity.size)
    {
      for (size_t i = 0; i < c->length; ++i)
        if (!mulib_arrowipc_valid_ (c, i)) ++nulls;
      if (nulls != c->null_count) return 0;
    }
  if (mulib_arrowipc_binary_ (c->field.kind))
    {
      size_t count, prev = 0;
      unsigned w = c->field.bit_width / 8;
      /* Writers can retain the original offsets buffer on an empty slice.
         No offsets or data bytes are needed to access zero rows. */
      if (!c->length) return 1;
      if (!mulib_ct_add_ (c->length, 1, &count)
          || !mulib_ct_mul_ (count, w, &n) || n > c->offsets.size) return 0;
      for (size_t i = 0; i < count; ++i)
        {
          uint64_t raw = mulib_ct_load_ (c->offsets.data + i * w, w, c->field.big_endian);
          if ((!i && raw) || raw < prev || raw > c->data.size
              || (w == 4 && raw > INT32_MAX) || (w == 8 && raw > INT64_MAX)) return 0;
          if (i && (c->field.kind == 5 || c->field.kind == 20) && mulib_arrowipc_valid_ (c, i - 1)
              && !mulib_utf8_validate (c->data.data + prev, (size_t)raw - prev)) return 0;
          prev = (size_t)raw;
        }
      return 1;
    }
  if (c->field.kind == 6) return c->data.size >= bitmap;
  return mulib_ct_mul_ (c->length, c->field.bit_width / 8, &n) && n <= c->data.size;
}
int
mulib_arrowipc_column (const mulib_flatbuffers_table_t *schema,
                       const mulib_arrowipc_message_t *m, size_t index,
                       size_t max_fields, size_t max_rows, mulib_arrowipc_column_t *out)
{
  uint64_t rows;
  size_t fields, nodes, npos, buffers, bpos, b = 0, end = 0, unused, count;
  mulib_arrowipc_column_t result;
  memset (&result, 0, sizeof result);
  if (!m || !out || m->version != 4 || m->kind != MULIB_ARROWIPC_RECORD_BATCH
      || !mulib_arrowipc_schema_count (schema, &fields) || fields > max_fields || index >= fields
      || !mulib_arrowipc_scalar_ (&m->header, 0, 8, 0, &rows) || rows > INT64_MAX || rows > max_rows
      || rows > SIZE_MAX || !mulib_arrowipc_vec_ (&m->header, 1, 16, &npos, &nodes) || nodes != fields
      || !mulib_arrowipc_vec_ (&m->header, 2, 16, &bpos, &buffers)
      || mulib_arrowipc_field_ (&m->header, 3, 4, &unused) != 0
      || !mulib_arrowipc_vec_ (&m->header, 4, 8, &unused, &count) || count) return 0;
  for (size_t i = 0; i < fields; ++i)
    {
      mulib_arrowipc_column_t c;
      uint64_t len = mulib_ct_load_ (m->header.file.data + npos + i * 16, 8, 0);
      uint64_t nulls = mulib_ct_load_ (m->header.file.data + npos + i * 16 + 8, 8, 0);
      memset (&c, 0, sizeof c);
      if (len != rows || nulls > len || !mulib_arrowipc_schema_field (schema, i, &c.field)
          || (!c.field.nullable && nulls)) return 0;
      c.length = (size_t)len; c.null_count = (size_t)nulls;
      if (c.field.kind == 1)
        {
          if (nulls != len) return 0;
        }
      else
        {
          if (b >= buffers || !mulib_arrowipc_buffer_ (m, bpos, b++, &c.validity, &end)) return 0;
          if (mulib_arrowipc_binary_ (c.field.kind)
              && (b >= buffers || !mulib_arrowipc_buffer_ (m, bpos, b++, &c.offsets, &end))) return 0;
          if (b >= buffers || !mulib_arrowipc_buffer_ (m, bpos, b++, &c.data, &end)
              || !mulib_arrowipc_col_validate_ (&c)) return 0;
        }
      if (i == index) result = c;
    }
  if (b != buffers) return 0;
  *out = result;
  return 1;
}
int
mulib_arrowipc_value_bits (const mulib_arrowipc_column_t *c, size_t row, uint64_t *bits)
{
  unsigned w;
  if (!c || !bits || row >= c->length) return -1;
  if (c->field.kind == 1) return 0;
  if (c->field.kind != 2 && c->field.kind != 3 && c->field.kind != 6) return -1;
  if (!mulib_arrowipc_valid_ (c, row)) return 0;
  if (c->field.kind == 6) *bits = (c->data.data[row / 8] >> (row % 8)) & 1;
  else { w = c->field.bit_width / 8; *bits = mulib_ct_load_ (c->data.data + row * w, w, c->field.big_endian); }
  return 1;
}
int
mulib_arrowipc_value_bytes (const mulib_arrowipc_column_t *c, size_t row, mulib_binfile_t *out)
{
  unsigned w;
  size_t lo, hi;
  if (!c || !out || row >= c->length) return -1;
  if (c->field.kind == 1) return 0;
  if (c->field.kind != 15 && !mulib_arrowipc_binary_ (c->field.kind)) return -1;
  if (!mulib_arrowipc_valid_ (c, row)) return 0;
  w = c->field.bit_width / 8;
  if (c->field.kind == 15)
    { out->data = c->data.data + row * w; out->size = w; return 1; }
  lo = (size_t)mulib_ct_load_ (c->offsets.data + row * w, w, c->field.big_endian);
  hi = (size_t)mulib_ct_load_ (c->offsets.data + (row + 1) * w, w, c->field.big_endian);
  out->data = c->data.data + lo; out->size = hi - lo;
  return 1;
}
#endif
