/** @file mulib-binary-item.h
 * @brief Allocation-free binary exchange cursors, borrowed slices, and item
 * views. Shared by the native binary codec kernels. A failed operation does
 * not advance the caller's cursor; all spans borrow immutable input storage.
 */
#ifndef MULIB_BINARY_ITEM_H
#define MULIB_BINARY_ITEM_H
#include "mulib-buffer.h"
#include "mulib-utf8.h"
typedef struct
{
  const unsigned char *data;
  size_t length;
} mulib_bin_slice;
typedef struct
{
  mulib_bin_slice input;
  size_t offset;
} mulib_bin_cursor;
typedef enum
{
  MULIB_BIN_NULL,
  MULIB_BIN_BOOL,
  MULIB_BIN_UINT,
  MULIB_BIN_NINT,
  MULIB_BIN_FLOAT,
  MULIB_BIN_TEXT,
  MULIB_BIN_BYTES,
  MULIB_BIN_ARRAY,
  MULIB_BIN_MAP,
  MULIB_BIN_TAG,
  MULIB_BIN_EXT,
  MULIB_BIN_SIMPLE
} mulib_bin_kind;
/* NINT is format-specific magnitude (CBOR: -1-u; ordinary signed formats:
 * two's complement raw bits or absolute magnitude as documented).
 * For FLOAT, number contains IEEE bits; tag records the bit width.
 * For containers, number counts children (map pairs); payload holds wire
 * children.
 */
typedef struct
{
  mulib_bin_kind kind;
  uint64_t number, tag;
  mulib_bin_slice payload, encoded;
} mulib_bin_item;
#ifndef MULIB_BIN_MAX_DEPTH
#define MULIB_BIN_MAX_DEPTH 64u
#endif
static inline mulib_bin_cursor
mulib_bin_cursor_make (const void *p, size_t n)
{
  mulib_bin_cursor c = { { (const unsigned char *)p, n }, 0 };
  return c;
}
static inline size_t
mulib_bin_remaining (const mulib_bin_cursor *c)
{
  return c && c->input.data && c->offset <= c->input.length
             ? c->input.length - c->offset
             : 0;
}
static inline int
mulib_bin_take (mulib_bin_cursor *c, uint64_t n, mulib_bin_slice *s)
{
  if (!c || !s || (!c->input.data && c->input.length)
      || c->offset > c->input.length
      || n > mulib_bin_remaining (c))
    return 0;
  s->data = c->input.data ? c->input.data + c->offset : NULL;
  s->length = (size_t)n;
  c->offset += (size_t)n;
  return 1;
}
static inline int
mulib_bin_octet (mulib_bin_cursor *c, unsigned *out)
{
  mulib_bin_slice s;
  if (!out || !mulib_bin_take (c, 1, &s))
    return 0;
  *out = s.data[0];
  return 1;
}
static inline int
mulib_bin_uint (mulib_bin_cursor *c, unsigned n, int little, uint64_t *out)
{
  mulib_bin_slice s;
  uint64_t v = 0;
  if (!out || n > 8 || !mulib_bin_take (c, n, &s))
    return 0;
  for (unsigned i = 0; i < n; ++i)
    v = (v << 8) | s.data[little ? n - 1 - i : i];
  *out = v;
  return 1;
}
static inline int
mulib_bin_put_uint (mulib_buffer_t *b, uint64_t v, unsigned n, int little)
{
  unsigned char bytes[8];
  if (n > 8)
    return 0;
  for (unsigned i = 0; i < n; ++i)
    bytes[little ? i : n - 1 - i] = (unsigned char)(v >> (i * 8u));
  return mulib_buffer_append (b, bytes, n);
}
static inline int
mulib_bin_exact (mulib_bin_cursor c)
{
  return (c.input.data || !c.input.length) && c.offset == c.input.length;
}
/* Appends a header and payload transactionally, including aliased input. */
static inline int
mulib_bin_join (mulib_buffer_t *b, const void *h, size_t hn, const void *p,
                size_t pn)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok = b && mulib_buffer_append (&tmp, h, hn)
           && mulib_buffer_append (&tmp, p, pn)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_bin_compare (mulib_bin_slice a, mulib_bin_slice b)
{
  size_t n = a.length < b.length ? a.length : b.length;
  int x = n ? memcmp (a.data, b.data, n) : 0;
  if (x)
    return x;
  return (a.length > b.length) - (a.length < b.length);
}
static inline uint64_t
mulib_bin_twos (uint64_t u, unsigned width)
{
  if (width < 8 && width && (u & (UINT64_C (1) << (width * 8 - 1))))
    u |= UINT64_MAX << (width * 8);
  return u;
}
#endif
