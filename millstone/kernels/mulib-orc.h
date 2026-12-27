/** @file mulib-orc.h
 * @brief ORC file-tail/stripe metadata, bounded compression streams,
 * byte-RLE and integer RLEv1 decoding. Define MULIB_IMPL_ORC, PROTOBUF,
 * VARINT, DEFLATE, BUFFER once. No complete ORC relational table decoder.
 */
#ifndef MULIB_ORC_H
#define MULIB_ORC_H
#include "mulib-binfile.h"
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_orc_compression
{
  MULIB_ORC_NONE = 0, MULIB_ORC_ZLIB, MULIB_ORC_SNAPPY,
  MULIB_ORC_LZO, MULIB_ORC_LZ4, MULIB_ORC_ZSTD
} mulib_orc_compression;
typedef struct mulib_orc
{
  mulib_binfile_t image, footer, metadata, postscript;
  mulib_orc_compression codec;
  size_t compression_block_size;
  unsigned version_major, version_minor;
} mulib_orc_t;
typedef struct mulib_orc_footer
{
  mulib_binfile_t decoded;
  uint64_t row_count, content_length, header_length;
  size_t stripes, types;
} mulib_orc_footer_t;
typedef struct mulib_orc_stripe
{
  size_t offset, index_length, data_length, footer_length;
  uint64_t row_count;
  mulib_binfile_t index, data, footer;
} mulib_orc_stripe_t;
/** Open ORC v0.11/v0.12 file, no encrypted-stripe-statistics extension.
 * Validate postscript and section bounds; footer decoding is separate. */
int mulib_orc_open (const void *bytes, size_t length, mulib_orc_t *out);
/** Optional decoder for other compression codecs. Must append at most limit
 * bytes to supplied fresh buffer; return 1 success. No implicit loading. */
typedef int (*mulib_orc_decoder_fn) (void *context, mulib_orc_compression,
                                     const void *, size_t, size_t limit,
                                     mulib_buffer_t *out);
/** Decode ORC chunk stream (footer, stripe stream, etc) with original chunks
 * and built-in raw DEFLATE for ZLIB; other compressed chunks require callback.
 * Appends atomically and respects aggregate and block-size budgets. */
int mulib_orc_decode_stream (const mulib_orc_t *, mulib_binfile_t stream,
                             size_t limit, mulib_orc_decoder_fn, void *context,
                             mulib_buffer_t *out);
/** Open decoded footer Protobuf; validate stripe bounds/order and sum rows.
 * Borrow both file bytes and caller-owned decoded footer. */
int mulib_orc_footer_open (const mulib_orc_t *, mulib_binfile_t decoded,
                            size_t max_fields, mulib_orc_footer_t *out);
/** Get stripe's validated spans by index. */
int mulib_orc_stripe (const mulib_orc_t *, const mulib_orc_footer_t *, size_t index,
                      size_t max_fields, mulib_orc_stripe_t *out);
/** Decode exact integer RLEv1 stream. signed_values uses ZigZag; signed
 * output represented as uint64_t two's-complement bits. Returns count,
 * bounded by capacity; output/count unchanged on failure. */
int mulib_orc_rlev1_decode (const void *, size_t length, int signed_values,
                            uint64_t *out, size_t capacity, size_t *written);
/** Decode exact ORC byte-RLE stream. */
int mulib_orc_byte_rle_decode (const void *, size_t length,
                               unsigned char *out, size_t capacity, size_t *written);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ORC) && !defined(MULIB_ORC_IMPLEMENTED)
#define MULIB_ORC_IMPLEMENTED
#include "detail/mulib-container-util.h"
#include "mulib-protobuf.h"
#include "mulib-deflate.h"
static int
mulib_orc_field_ (mulib_ct_cursor_ *c, mulib_protobuf_field_t *f)
{
  size_t n;
  if (c->pos == c->n) return 0;
  if (mulib_protobuf_read (c->p + c->pos, c->n - c->pos, f, &n) != 1) return -1;
  c->pos += n;
  return 1;
}
int
mulib_orc_open (const void *bytes, size_t n, mulib_orc_t *out)
{
  const unsigned char *p = (const unsigned char *)bytes;
  mulib_orc_t r;
  mulib_ct_cursor_ c;
  mulib_protobuf_field_t f;
  size_t ps, versions = 0;
  uint64_t footer = 0, metadata = 0;
  unsigned seen = 0;
  int k;
  memset (&r, 0, sizeof r);
  if (!p || !out || n < 5 || memcmp (p, "ORC", 3)) return 0;
  ps = p[n - 1];
  if (!ps || ps > n - 4) return 0;
  c.p = p + n - 1 - ps; c.n = ps; c.pos = 0;
  r.compression_block_size = 256 * 1024;
  while ((k = mulib_orc_field_ (&c, &f)) == 1)
    {
      unsigned bit = 0;
      switch (f.number)
        {
        case 1: bit = 1; if (f.wire) return 0; footer = f.value; break;
        case 2: bit = 2; if (f.wire || f.value > 5) return 0; r.codec = (mulib_orc_compression)f.value; break;
        case 3: bit = 4; if (f.wire || f.value > SIZE_MAX || !f.value) return 0;
          r.compression_block_size = (size_t)f.value; break;
        case 4:
          if (f.wire == 0)
            {
              if (versions > 1 || f.value > UINT32_MAX) return 0;
              if (versions++) r.version_minor = (unsigned)f.value; else r.version_major = (unsigned)f.value;
            }
          else if (f.wire == 2)
            {
              size_t pos = 0, used;
              uint64_t v;
              while (pos < f.length)
                {
                  if (versions > 1 || !mulib_varint_decode (f.data + pos, f.length - pos, &v, &used)
                      || v > UINT32_MAX) return 0;
                  if (versions++) r.version_minor = (unsigned)v; else r.version_major = (unsigned)v;
                  pos += used;
                }
            }
          else return 0;
          break;
        case 5: bit = 8; if (f.wire) return 0; metadata = f.value; break;
        case 7: if (f.wire || f.value) return 0; break; /* encrypted stripe stats unsupported */
        case 8000: bit = 16; if (f.wire != 2 || f.length != 3 || memcmp (f.data, "ORC", 3)) return 0; break;
        default: break;
        }
      if (seen & bit) return 0;
      seen |= bit;
    }
  if (k < 0 || !(seen & 1) || !footer || footer > n - ps - 4
      || metadata > n - ps - 4 - (size_t)footer || versions != 2
      || r.version_major != 0 || (r.version_minor != 11 && r.version_minor != 12)) return 0;
  r.image.data = p; r.image.size = n;
  r.postscript.data = c.p; r.postscript.size = ps;
  r.footer.data = c.p - (size_t)footer; r.footer.size = (size_t)footer;
  r.metadata.data = r.footer.data - (size_t)metadata; r.metadata.size = (size_t)metadata;
  *out = r;
  return 1;
}
int
mulib_orc_decode_stream (const mulib_orc_t *r, mulib_binfile_t stream,
                         size_t limit, mulib_orc_decoder_fn decoder, void *ctx,
                         mulib_buffer_t *out)
{
  mulib_buffer_t tmp, part;
  mulib_ct_cursor_ c;
  int ok = 0;
  if (!r || !out || (!stream.data && stream.size) || r->codec > MULIB_ORC_ZSTD) return 0;
  if (r->codec == MULIB_ORC_NONE)
    return stream.size <= limit && mulib_buffer_append (out, stream.data, stream.size);
  if (!r->compression_block_size) return 0;
  c.p = stream.data; c.n = stream.size; c.pos = 0;
  mulib_buffer_init (&tmp);
  while (c.pos < c.n)
    {
      uint64_t head;
      size_t n, budget = limit - tmp.length;
      const unsigned char *p;
      if (budget > r->compression_block_size) budget = r->compression_block_size;
      if (!mulib_ct_uint_ (&c, 3, 0, &head) || !(n = (size_t)(head >> 1))
          || !mulib_ct_take_ (&c, n, &p)) goto done;
      if (head & 1)
        {
          if (n > budget || !mulib_buffer_append (&tmp, p, n)) goto done;
        }
      else if (r->codec == MULIB_ORC_ZLIB)
        {
          if (mulib_deflate_decode (p, n, budget, &tmp) != MULIB_DEFLATE_OK) goto done;
        }
      else
        {
          if (!decoder) goto done;
          mulib_buffer_init (&part);
          if (!decoder (ctx, r->codec, p, n, budget, &part) || part.length > budget
              || part.length > part.capacity || (!part.data && part.length)
              || !mulib_buffer_append (&tmp, part.data, part.length))
            { mulib_buffer_free (&part); goto done; }
          mulib_buffer_free (&part);
        }
    }
  ok = mulib_buffer_append (out, tmp.data, tmp.length);
done:
  mulib_buffer_free (&tmp);
  return ok;
}
static int
mulib_orc_stripe_parse_ (const mulib_orc_t *file, mulib_binfile_t s, size_t *budget, mulib_orc_stripe_t *out)
{
  mulib_ct_cursor_ c;
  mulib_protobuf_field_t f;
  mulib_orc_stripe_t r;
  uint64_t a[5] = {0,0,0,0,0};
  unsigned seen = 0;
  size_t end;
  int k;
  c.p = s.data; c.n = s.size; c.pos = 0;
  while ((k = mulib_orc_field_ (&c, &f)) == 1)
    {
      if (!*budget) return 0;
      --*budget;
      if (f.number >= 1 && f.number <= 5)
        {
          unsigned bit = 1u << (f.number - 1);
          if (f.wire || (seen & bit)) return 0;
          seen |= bit; a[f.number - 1] = f.value;
        }
      else if (f.number >= 6) return 0; /* encrypted/extended stripe metadata */
    }
  if (k < 0 || seen != 31 || a[0] < 3 || a[0] > SIZE_MAX || a[1] > SIZE_MAX
      || a[2] > SIZE_MAX || a[3] > SIZE_MAX || !a[3]) return 0;
  r.offset = (size_t)a[0]; r.index_length = (size_t)a[1];
  r.data_length = (size_t)a[2]; r.footer_length = (size_t)a[3]; r.row_count = a[4];
  if (!mulib_ct_add_ (r.offset, r.index_length, &end)
      || !mulib_ct_add_ (end, r.data_length, &end)
      || !mulib_ct_add_ (end, r.footer_length, &end)
      || end > (size_t)(file->metadata.data - file->image.data)) return 0;
  r.index.data = file->image.data + r.offset; r.index.size = r.index_length;
  r.data.data = r.index.data + r.index_length; r.data.size = r.data_length;
  r.footer.data = r.data.data + r.data_length; r.footer.size = r.footer_length;
  *out = r;
  return 1;
}
int
mulib_orc_footer_open (const mulib_orc_t *file, mulib_binfile_t s,
                       size_t max_fields, mulib_orc_footer_t *out)
{
  mulib_orc_footer_t r;
  mulib_ct_cursor_ c;
  mulib_protobuf_field_t f;
  uint64_t rows = 0;
  size_t end = 3;
  unsigned seen = 0;
  int k;
  if (!file || !out || !s.data || !s.size) return 0;
  memset (&r, 0, sizeof r); r.decoded = s;
  c.p = s.data; c.n = s.size; c.pos = 0;
  while ((k = mulib_orc_field_ (&c, &f)) == 1)
    {
      unsigned bit = 0;
      if (!max_fields) return 0;
      --max_fields;
      switch (f.number)
        {
        case 1: bit = 1; if (f.wire) return 0; r.header_length = f.value; break;
        case 2: bit = 2; if (f.wire) return 0; r.content_length = f.value; break;
        case 3:
          {
            mulib_orc_stripe_t stripe;
            mulib_binfile_t span;
            span.data = f.data; span.size = f.length;
            if (f.wire != 2 || !mulib_orc_stripe_parse_ (file, span, &max_fields, &stripe)
                || stripe.offset < end || stripe.row_count > UINT64_MAX - rows) return 0;
            rows += stripe.row_count; ++r.stripes;
            end = stripe.offset + stripe.index_length + stripe.data_length + stripe.footer_length;
            break;
          }
        case 4: if (f.wire != 2) return 0; ++r.types; break;
        case 6: bit = 4; if (f.wire) return 0; r.row_count = f.value; break;
        case 10: return 0; /* encrypted file */
        default: break;
        }
      if (seen & bit) return 0;
      seen |= bit;
    }
  if (k < 0 || seen != 7 || r.header_length != 3 || !r.types
      || r.row_count != rows || r.content_length > (uint64_t)(file->metadata.data - file->image.data)
      || r.content_length < end - (size_t)r.header_length) return 0;
  *out = r;
  return 1;
}
int
mulib_orc_stripe (const mulib_orc_t *file, const mulib_orc_footer_t *footer,
                  size_t index, size_t max_fields, mulib_orc_stripe_t *out)
{
  mulib_ct_cursor_ c;
  mulib_protobuf_field_t f;
  if (!file || !footer || !out || index >= footer->stripes) return 0;
  c.p = footer->decoded.data; c.n = footer->decoded.size; c.pos = 0;
  while (mulib_orc_field_ (&c, &f) == 1)
    {
      if (!max_fields) return 0;
      --max_fields;
      if (f.number == 3)
        {
          if (!index)
            {
              mulib_binfile_t s;
              s.data = f.data; s.size = f.length;
              return f.wire == 2 && mulib_orc_stripe_parse_ (file, s, &max_fields, out);
            }
          --index;
        }
    }
  return 0;
}
static int
mulib_orc_integer_ (mulib_ct_cursor_ *c, int sign, uint64_t *out)
{
  uint64_t x;
  size_t used;
  if (!mulib_varint_decode (c->p + c->pos, c->n - c->pos, &x, &used)) return 0;
  c->pos += used;
  *out = sign ? (x >> 1) ^ (UINT64_C (0) - (x & 1)) : x;
  return 1;
}
static int
mulib_orc_step_ (uint64_t *x, int delta, int sign)
{
  /* Bias the signed representation into monotonically ordered unsigned
     integers, making overflow checks independent of signed conversion. */
  uint64_t v = *x ^ (sign ? (UINT64_C (1) << 63) : 0);
  if (delta < 0)
    { if (v < (unsigned)(-delta)) return 0; v -= (unsigned)(-delta); }
  else
    { if (v > UINT64_MAX - (unsigned)delta) return 0; v += (unsigned)delta; }
  *x = v ^ (sign ? (UINT64_C (1) << 63) : 0);
  return 1;
}
static int
mulib_orc_rle_pass_ (const void *p, size_t n, int sign, uint64_t *out, size_t cap, size_t *written)
{
  mulib_ct_cursor_ c;
  size_t count = 0;
  c.p = (const unsigned char *)p; c.n = n; c.pos = 0;
  while (c.pos < c.n)
    {
      unsigned h = c.p[c.pos++];
      size_t run = h < 128 ? h + 3 : 256 - h;
      uint64_t x;
      if (run > cap - count) return 0;
      if (h < 128)
        {
          int d;
          if (c.pos == c.n) return 0;
          d = c.p[c.pos++];
          if (d >= 128) d -= 256;
          if (!mulib_orc_integer_ (&c, sign, &x)) return 0;
          for (size_t i = 0; i < run; ++i)
            {
              if (out) out[count + i] = x;
              if (i + 1 < run && !mulib_orc_step_ (&x, d, sign)) return 0;
            }
        }
      else
        for (size_t i = 0; i < run; ++i)
          {
            if (!mulib_orc_integer_ (&c, sign, &x)) return 0;
            if (out) out[count + i] = x;
          }
      count += run;
    }
  *written = count;
  return 1;
}
int
mulib_orc_rlev1_decode (const void *p, size_t n, int sign,
                        uint64_t *out, size_t cap, size_t *written)
{
  size_t count;
  if ((!p && n) || (!out && cap) || !written || (sign != 0 && sign != 1)
      || !mulib_orc_rle_pass_ (p, n, sign, NULL, cap, &count)) return 0;
  /* Input and output must not alias. */
  return mulib_orc_rle_pass_ (p, n, sign, out, cap, written);
}
static int
mulib_orc_byte_pass_ (const void *p, size_t n, unsigned char *out, size_t cap, size_t *written)
{
  mulib_ct_cursor_ c;
  size_t count = 0;
  c.p = (const unsigned char *)p; c.n = n; c.pos = 0;
  while (c.pos < c.n)
    {
      unsigned h = c.p[c.pos++];
      size_t run = h < 128 ? h + 3 : 256 - h;
      const unsigned char *data;
      if (run > cap - count || !mulib_ct_take_ (&c, h < 128 ? 1 : run, &data)) return 0;
      if (out)
        {
          if (h < 128) memset (out + count, *data, run);
          else memcpy (out + count, data, run);
        }
      count += run;
    }
  *written = count;
  return 1;
}
int
mulib_orc_byte_rle_decode (const void *p, size_t n, unsigned char *out,
                           size_t cap, size_t *written)
{
  size_t count;
  if ((!p && n) || (!out && cap) || !written
      || !mulib_orc_byte_pass_ (p, n, NULL, cap, &count)) return 0;
  return mulib_orc_byte_pass_ (p, n, out, cap, written);
}
#endif
