/** @file mulib-bson-native.h
 * @brief BSON native element views and document composition. Handles all
 * BSON 1.1 wire element kinds, including separate binary subtype, decimal128,
 * ObjectId, timestamps, regular expressions, code and deprecated types.
 * Structural validation does not interpret regexes, JavaScript or decimals.
 */
#ifndef MULIB_BSON_NATIVE_H
#define MULIB_BSON_NATIVE_H
#include "mulib-binary-item.h"
typedef struct
{
  unsigned type;
  mulib_bin_slice key, value, encoded;
} mulib_bson_native_element;
static inline int
mulib_bson_native_cstr_ (mulib_bin_cursor *c, mulib_bin_slice *s)
{
  size_t n = mulib_bin_remaining (c);
  if (!n)
    return 0;
  const unsigned char *p = c->input.data + c->offset,
                      *z = (const unsigned char *)memchr (p, 0, n);
  if (!z || !mulib_utf8_validate (p, (size_t)(z - p)))
    return 0;
  s->data = p;
  s->length = (size_t)(z - p);
  c->offset += s->length + 1;
  return 1;
}
static inline int
mulib_bson_native_string_ (mulib_bin_cursor *c)
{
  uint64_t n;
  mulib_bin_slice s;
  return mulib_bin_uint (c, 4, 1, &n) && n > 0 && n <= INT32_MAX
         && mulib_bin_take (c, n, &s) && s.data[s.length - 1] == 0
         && mulib_utf8_validate (s.data, s.length - 1);
}
static inline int mulib_bson_native_doc_ (mulib_bin_cursor *,
                                          mulib_bin_slice *, unsigned, int);
static inline int
mulib_bson_native_scan_ (mulib_bin_cursor *c, mulib_bson_native_element *e,
                         unsigned depth)
{
  unsigned t;
  uint64_t n, v;
  size_t start = c->offset, body;
  mulib_bin_slice x;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_octet (c, &t)
      || !mulib_bson_native_cstr_ (c, &e->key))
    return 0;
  body = c->offset;
  switch (t)
    {
    case 0x01:
    case 0x09:
    case 0x11:
    case 0x12:
      if (!mulib_bin_take (c, 8, &x))
        return 0;
      break;
    case 0x10:
      if (!mulib_bin_take (c, 4, &x))
        return 0;
      break;
    case 0x13:
      if (!mulib_bin_take (c, 16, &x))
        return 0;
      break;
    case 0x07:
      if (!mulib_bin_take (c, 12, &x))
        return 0;
      break;
    case 0x02:
    case 0x0d:
    case 0x0e:
      if (!mulib_bson_native_string_ (c))
        return 0;
      break;
    case 0x03:
    case 0x04:
      if (!mulib_bson_native_doc_ (c, &x, depth + 1, t == 4))
        return 0;
      break;
    case 0x05:
      {
        unsigned subtype;
        if (!mulib_bin_uint (c, 4, 1, &n) || n > INT32_MAX
            || !mulib_bin_octet (c, &subtype) || !mulib_bin_take (c, n, &x))
          return 0;
        if (subtype == 2)
          {
            mulib_bin_cursor q = mulib_bin_cursor_make (x.data, x.length);
            if (!mulib_bin_uint (&q, 4, 1, &v) || v != n - 4)
              return 0;
          }
        break;
      }
    case 0x08:
      if (!mulib_bin_uint (c, 1, 1, &v) || v > 1)
        return 0;
      break;
    case 0x0b:
      if (!mulib_bson_native_cstr_ (c, &x) || !mulib_bson_native_cstr_ (c, &x))
        return 0;
      break;
    case 0x0c:
      if (!mulib_bson_native_string_ (c) || !mulib_bin_take (c, 12, &x))
        return 0;
      break;
    case 0x0f:
      {
        mulib_bin_cursor q;
        if (!mulib_bin_uint (c, 4, 1, &n) || n < 14 || n > INT32_MAX
            || !mulib_bin_take (c, n - 4, &x))
          return 0;
        q = mulib_bin_cursor_make (x.data, x.length);
        if (!mulib_bson_native_string_ (&q)
            || !mulib_bson_native_doc_ (&q, &x, depth + 1, 0)
            || !mulib_bin_exact (q))
          return 0;
        break;
      }
    case 0x06:
    case 0x0a:
    case 0x7f:
    case 0xff:
      break;
    default:
      return 0;
    }
  e->type = t;
  e->value.data = c->input.data + body;
  e->value.length = c->offset - body;
  e->encoded.data = c->input.data + start;
  e->encoded.length = c->offset - start;
  return 1;
}
static inline int
mulib_bson_native_doc_ (mulib_bin_cursor *c, mulib_bin_slice *elements,
                        unsigned depth, int array)
{
  uint64_t n;
  mulib_bin_slice s;
  size_t index = 0;
  if (depth > MULIB_BIN_MAX_DEPTH || !mulib_bin_uint (c, 4, 1, &n) || n < 5
      || n > INT32_MAX || !mulib_bin_take (c, n - 4, &s)
      || s.data[s.length - 1])
    return 0;
  mulib_bin_cursor p = mulib_bin_cursor_make (s.data, s.length - 1);
  while (mulib_bin_remaining (&p))
    {
      mulib_bson_native_element e;
      if (!mulib_bson_native_scan_ (&p, &e, depth))
        return 0;
      if (array)
        {
          char key[32];
          int k = snprintf (key, sizeof key, "%zu", index++);
          if (k < 0 || (size_t)k >= sizeof key || (size_t)k != e.key.length
              || memcmp (key, e.key.data, e.key.length))
            return 0;
        }
    }
  elements->data = s.data;
  elements->length = s.length - 1;
  return 1;
}
/* Returns the encoded element sequence (without length/final terminator). */
static inline int
mulib_bson_native_document (const void *p, size_t n, mulib_bin_slice *elements)
{
  mulib_bin_cursor c = mulib_bin_cursor_make (p, n);
  mulib_bin_slice s;
  if (!elements || !mulib_bson_native_doc_ (&c, &s, 0, 0)
      || !mulib_bin_exact (c))
    return 0;
  *elements = s;
  return 1;
}
static inline int
mulib_bson_native_next (mulib_bin_cursor *c, mulib_bson_native_element *e)
{
  if (!c || !e)
    return 0;
  mulib_bin_cursor p = *c;
  mulib_bson_native_element v;
  if (!mulib_bson_native_scan_ (&p, &v, 0))
    return 0;
  *e = v;
  *c = p;
  return 1;
}
static inline int
mulib_bson_native_put_element (mulib_buffer_t *b, unsigned t, const char *key,
                               size_t kn, const void *value, size_t vn)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  mulib_bin_cursor c;
  mulib_bson_native_element e;
  if (t > 255 || (!key && kn) || (kn && memchr (key, 0, kn))
      || !mulib_utf8_validate ((const unsigned char *)key, kn)
      || (!value && vn))
    return 0;
  int ok = mulib_bin_put_uint (&tmp, t, 1, 0)
           && mulib_buffer_append (&tmp, key, kn)
           && mulib_buffer_append (&tmp, "", 1)
           && mulib_buffer_append (&tmp, value, vn);
  c = mulib_bin_cursor_make (tmp.data, tmp.length);
  ok = ok && mulib_bson_native_next (&c, &e) && mulib_bin_exact (c)
       && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_bson_native_put_document (mulib_buffer_t *b, const void *elements,
                                size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  mulib_bin_slice s;
  int ok = n <= INT32_MAX - 5 && mulib_bin_put_uint (&tmp, n + 5, 4, 1)
           && mulib_buffer_append (&tmp, elements, n)
           && mulib_buffer_append (&tmp, "", 1)
           && mulib_bson_native_document (tmp.data, tmp.length, &s)
           && mulib_buffer_append (b, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
static inline int
mulib_bson_native_put_binary (mulib_buffer_t *b, const char *k, size_t kn,
                              unsigned subtype, const void *p, size_t n)
{
  mulib_buffer_t tmp = { NULL, 0, 0 };
  int ok
      = subtype <= 255 && n <= (size_t)INT32_MAX - (subtype == 2 ? 4u : 0u)
        && mulib_bin_put_uint (&tmp, n + (subtype == 2 ? 4 : 0), 4, 1)
        && mulib_bin_put_uint (&tmp, subtype, 1, 0)
        && (subtype != 2 || mulib_bin_put_uint (&tmp, n, 4, 1))
        && mulib_buffer_append (&tmp, p, n)
        && mulib_bson_native_put_element (b, 5, k, kn, tmp.data, tmp.length);
  mulib_buffer_free (&tmp);
  return ok;
}
#endif
