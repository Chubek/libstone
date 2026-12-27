/** @file mulib-protobuf.h
 * @brief Schema-free Protobuf wire fields (varint/fixed64/bytes/fixed32).
 * Define MULIB_IMPL_PROTOBUF, VARINT and BUFFER. Legacy read/write omit groups;
 * the bounded next/write_group API handles matching groups.
 * Read: 1 field, 0 truncated, -1 invalid. Failure unchanged. Write: 1/0,
 * failure-atomic append. No generated messages or implicit signed conversion.
 */
#ifndef MULIB_PROTOBUF_H
#define MULIB_PROTOBUF_H
#include "mulib-buffer.h"
#include "mulib-varint.h"
#include "mulib-schemawire.h"
#ifdef __cplusplus
extern "C"
{
#endif
  typedef struct mulib_protobuf_field
  {
    uint32_t number;
    unsigned wire;
    uint64_t value;
    const unsigned char *data;
    size_t length;
  } mulib_protobuf_field_t;
  int mulib_protobuf_read (const void *data, size_t length,
                           mulib_protobuf_field_t *out, size_t *consumed);
  int mulib_protobuf_write (mulib_buffer_t *out,
                            const mulib_protobuf_field_t *field);
  uint64_t mulib_protobuf_zigzag (int64_t value);
  int64_t mulib_protobuf_unzigzag (uint64_t value);
  /** Borrow whole encoded field, including legacy matching group tags.
   * Cursor and item budget unchanged on failure. max_depth <= 64.
   * Return 1 field, 0 exact end, -1 malformed/truncated/exhausted budget. */
  typedef struct mulib_protobuf_item
  {
    mulib_protobuf_field_t field;
    mulib_schemawire_span_t encoded;
  } mulib_protobuf_item_t;
  int mulib_protobuf_next (mulib_schemawire_reader_t *, unsigned max_depth,
                           size_t *field_budget, mulib_protobuf_item_t *);
  /** Read an individual packed scalar in wire type 0, 1 or 5. */
  int mulib_protobuf_packed_next (mulib_schemawire_reader_t *, unsigned wire,
                                  uint64_t *);
  /** Append group with already encoded/validated matching body. */
  int mulib_protobuf_write_group (mulib_buffer_t *, uint32_t,
                                  const void *, size_t, size_t field_budget);

#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PROTOBUF) && !defined(MULIB_PROTOBUF_IMPLEMENTED)
#define MULIB_PROTOBUF_IMPLEMENTED
static int
mulib_protobuf_var_ (const unsigned char *s, size_t n, uint64_t *v,
                     size_t *used)
{
  if (mulib_varint_decode (s, n, v, used))
    return 1;
  for (size_t i = 0; i < n && i < 10; ++i)
    if (!(s[i] & 128))
      return -1;
  return n >= 10 ? -1 : 0;
}
int
mulib_protobuf_read (const void *p, size_t n, mulib_protobuf_field_t *out,
                     size_t *used)
{
  const unsigned char *s = (const unsigned char *)p;
  mulib_protobuf_field_t f = { 0 };
  uint64_t tag, len;
  size_t at, k;
  int rc;
  if ((!p && n) || !out || !used)
    return -1;
  rc = mulib_protobuf_var_ (s, n, &tag, &at);
  if (rc != 1)
    return rc;
  if (!(tag >> 3) || (tag >> 3) > 0x1fffffff)
    return -1;
  f.number = (uint32_t)(tag >> 3);
  f.wire = (unsigned)(tag & 7);
  if (f.wire == 0)
    {
      rc = mulib_protobuf_var_ (s + at, n - at, &f.value, &k);
      if (rc != 1)
        return rc;
      at += k;
    }
  else if (f.wire == 2)
    {
      rc = mulib_protobuf_var_ (s + at, n - at, &len, &k);
      if (rc != 1)
        return rc;
      at += k;
      if (len > n - at)
        return 0;
      f.data = s + at;
      f.length = (size_t)len;
      at += f.length;
    }
  else if (f.wire == 1 || f.wire == 5)
    {
      k = f.wire == 1 ? 8 : 4;
      if (n - at < k)
        return 0;
      for (size_t i = 0; i < k; ++i)
        f.value |= (uint64_t)s[at + i] << (8 * i);
      at += k;
    }
  else
    return -1;
  *out = f;
  *used = at;
  return 1;
}
int
mulib_protobuf_write (mulib_buffer_t *out, const mulib_protobuf_field_t *f)
{
  unsigned char h[20];
  size_t n, k;
  mulib_buffer_t b = { 0 };
  int ok;
  if (!out || !f || !f->number || f->number > 0x1fffffff
      || (f->wire != 0 && f->wire != 1 && f->wire != 2 && f->wire != 5)
      || (f->wire == 2 && !f->data && f->length)
      || (f->wire == 5 && f->value > UINT32_MAX))
    return 0;
  n = mulib_varint_encode (((uint64_t)f->number << 3) | f->wire, h);
  if (!f->wire)
    n += mulib_varint_encode (f->value, h + n);
  else if (f->wire == 2)
    n += mulib_varint_encode (f->length, h + n);
  else
    {
      k = f->wire == 1 ? 8 : 4;
      for (size_t i = 0; i < k; ++i)
        h[n++] = (unsigned char)(f->value >> (8 * i));
    }
  ok = mulib_buffer_append (&b, h, n)
       && (f->wire != 2 || mulib_buffer_append (&b, f->data, f->length))
       && mulib_buffer_append (out, b.data, b.length);
  mulib_buffer_free (&b);
  return ok;
}
uint64_t
mulib_protobuf_zigzag (int64_t v)
{
  return v < 0 ? ((uint64_t)(-(v + 1)) << 1) | 1 : (uint64_t)v << 1;
}
int64_t
mulib_protobuf_unzigzag (uint64_t v)
{
  return v & 1 ? -1 - (int64_t)(v >> 1) : (int64_t)(v >> 1);
}

static int
mulib_protobuf_scan_ (mulib_schemawire_reader_t *r, unsigned depth, size_t *budget,
                      mulib_protobuf_item_t *out)
{
  if (!depth || !*budget || !mulib_schemawire_can_read (r, 1))
    return 0;
  size_t start = r->offset, used;
  uint64_t tag;
  if (!mulib_schemawire_var_read (r, &tag, 0) || !(tag >> 3)
      || (tag >> 3) > 0x1fffffff || (tag & 7) == 4)
    return 0;
  --*budget;
  mulib_protobuf_item_t item;
  memset (&item, 0, sizeof (item));
  if ((tag & 7) == 3)
    {
      size_t body = r->offset;
      item.field.number = (uint32_t)(tag >> 3);
      item.field.wire = 3;
      for (;;)
        {
          size_t end = r->offset;
          mulib_schemawire_reader_t c = *r;
          uint64_t close;
          if (!mulib_schemawire_var_read (&c, &close, 0))
            return 0;
          if ((close & 7) == 4)
            {
              if ((close >> 3) != item.field.number)
                return 0;
              item.field.data = r->data + body;
              item.field.length = end - body;
              *r = c;
              break;
            }
          mulib_protobuf_item_t nested;
          if (!mulib_protobuf_scan_ (r, depth - 1, budget, &nested))
            return 0;
        }
    }
  else
    {
      if (mulib_protobuf_read (r->data + start, r->length - start,
                               &item.field, &used) != 1)
        return 0;
      r->offset = start + used;
    }
  item.encoded.data = r->data + start;
  item.encoded.length = r->offset - start;
  *out = item;
  return 1;
}
int
mulib_protobuf_next (mulib_schemawire_reader_t *r, unsigned depth, size_t *budget,
                     mulib_protobuf_item_t *out)
{
  if (!budget || !out || !mulib_schemawire_can_read (r, 0) || depth > 64)
    return -1;
  if (r->offset == r->length)
    return 0;
  mulib_schemawire_reader_t c = *r;
  size_t b = *budget;
  mulib_protobuf_item_t item;
  if (!mulib_protobuf_scan_ (&c, depth, &b, &item))
    return -1;
  *r = c; *budget = b; *out = item;
  return 1;
}
int
mulib_protobuf_packed_next (mulib_schemawire_reader_t *r, unsigned wire,
                            uint64_t *v)
{
  if (!v || !mulib_schemawire_can_read (r, 0)
      || (wire != 0 && wire != 1 && wire != 5))
    return -1;
  if (r->offset == r->length)
    return 0;
  return (wire ? mulib_schemawire_uint_read (r, wire == 1 ? 8 : 4, 0, v)
                : mulib_schemawire_var_read (r, v, 0)) ? 1 : -1;
}
int
mulib_protobuf_write_group (mulib_buffer_t *out, uint32_t id, const void *p,
                            size_t n, size_t budget)
{
  if (!out || !id || id > 0x1fffffff || (!p && n))
    return 0;
  mulib_schemawire_reader_t c = { (const unsigned char *)p, n, 0 };
  mulib_protobuf_item_t item;
  while (c.offset < n)
    if (mulib_protobuf_next (&c, 63, &budget, &item) != 1)
      return 0;
  unsigned char begin[10], end[10];
  size_t a = mulib_varint_encode (((uint64_t)id << 3) | 3, begin);
  size_t b = mulib_varint_encode (((uint64_t)id << 3) | 4, end);
  mulib_buffer_t tmp = { 0 };
  int ok = mulib_buffer_append (&tmp, begin, a)
      && mulib_buffer_append (&tmp, p, n)
      && mulib_buffer_append (&tmp, end, b)
      && mulib_buffer_append (out, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
