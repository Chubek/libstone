/** Internal strict metadata profiles built over mulib-json.
 * JSON grammar and string decoding are provided by mulib-json. This pass
 * rejects duplicate object members and rounded/noninteger dimension tokens.
 */
#ifndef MULIB_CONTAINER_JSON_H
#define MULIB_CONTAINER_JSON_H
#include "../mulib-json.h"
#include "mulib-container-util.h"
static inline void
mulib_ct_json_ws_ (mulib_ct_cursor_ *c)
{
  while (c->pos < c->n && (c->p[c->pos] == ' ' || c->p[c->pos] == '\t'
                          || c->p[c->pos] == '\r' || c->p[c->pos] == '\n'))
    ++c->pos;
}
static inline int
mulib_ct_json_char_ (mulib_ct_cursor_ *c, unsigned char b)
{
  mulib_ct_json_ws_ (c);
  if (c->pos == c->n || c->p[c->pos] != b) return 0;
  ++c->pos;
  return 1;
}
static inline int
mulib_ct_json_string_ (mulib_ct_cursor_ *c)
{
  if (!mulib_ct_json_char_ (c, '"')) return 0;
  while (c->pos < c->n)
    {
      unsigned b = c->p[c->pos++];
      if (b == '"') return 1;
      if (b == '\\')
        { if (c->pos == c->n) return 0; ++c->pos; }
    }
  return 0;
}
static inline int
mulib_ct_json_size_ (const mulib_json_t *v, size_t *out)
{
  double d;
  if (!v || mulib_json_typeof (v) != MULIB_JSON_NUMBER) return 0;
  d = mulib_json_numeric (v);
  /* Convert first to a type that can represent the entire exact range.
     Above 2^53-1 the JSON number cannot distinguish adjacent integers. */
  if (!(d >= 0 && d <= 9007199254740991.0)
      || (uint64_t)d > SIZE_MAX || (double)(uint64_t)d != d) return 0;
  *out = (size_t)(uint64_t)d;
  return 1;
}
/* Parse already syntax-checked JSON in parallel with its tree. Object
   cardinality is checked recursively, including keys made equal by escapes.
   Nonnegative exact integers required except an optional root fill_value. */
static inline int
mulib_ct_json_walk_ (mulib_ct_cursor_ *c, const mulib_json_t *v,
                     unsigned depth, int exact, int zarr_fill)
{
  size_t count = 0;
  mulib_json_type t = mulib_json_typeof (v);
  if (!v || depth > 128) return 0;
  if (t == MULIB_JSON_OBJECT || t == MULIB_JSON_ARRAY)
    {
      unsigned char open = t == MULIB_JSON_OBJECT ? '{' : '[';
      unsigned char close = t == MULIB_JSON_OBJECT ? '}' : ']';
      if (!mulib_ct_json_char_ (c, open)) return 0;
      if (mulib_ct_json_char_ (c, close)) return mulib_json_size (v) == 0;
      for (;;)
        {
          int child_exact = exact;
          if (count >= mulib_json_size (v)) return 0;
          if (t == MULIB_JSON_OBJECT)
            {
              if (zarr_fill && depth == 0)
                {
                  size_t keylen = 0;
                  const char *key = mulib_json_key (v, count, &keylen);
                  if (key && keylen == 10 && !memcmp (key, "fill_value", 10)) child_exact = 0;
                }
              if (!mulib_ct_json_string_ (c) || !mulib_ct_json_char_ (c, ':')) return 0;
            }
          if (!mulib_ct_json_walk_ (c, mulib_json_at (v, count), depth + 1,
                                    child_exact, 0)) return 0;
          ++count;
          if (mulib_ct_json_char_ (c, close)) return count == mulib_json_size (v);
          if (!mulib_ct_json_char_ (c, ',')) return 0;
        }
    }
  if (t == MULIB_JSON_STRING) return mulib_ct_json_string_ (c);
  mulib_ct_json_ws_ (c);
  {
    size_t start = c->pos;
    while (c->pos < c->n)
      {
        unsigned b = c->p[c->pos];
        if (b == '}' || b == ']' || b == ',' || b == ' ' || b == '\t' || b == '\r' || b == '\n')
          break;
        ++c->pos;
      }
    if (start == c->pos) return 0;
    if (t == MULIB_JSON_NUMBER && exact)
      {
        size_t a, b;
        return mulib_ct_dec_ (c->p + start, c->pos - start, &a)
          && mulib_ct_json_size_ (v, &b) && a == b;
      }
  }
  return 1;
}
static inline mulib_json_t *
mulib_ct_json_parse_ (const void *bytes, size_t n, int zarr_fill)
{
  mulib_ct_cursor_ c;
  mulib_json_t *v = mulib_json_parse ((const char *)bytes, n, NULL);
  if (!v) return NULL;
  c.p = (const unsigned char *)bytes; c.n = n; c.pos = 0;
  if (!mulib_ct_json_walk_ (&c, v, 0, 1, zarr_fill))
    {
      mulib_json_destroy (v);
      return NULL;
    }
  mulib_ct_json_ws_ (&c);
  if (c.pos != n)
    {
      mulib_json_destroy (v);
      return NULL;
    }
  return v;
}
#endif
