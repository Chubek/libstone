#ifndef MULIB_SCRAPE_VALIDATE_H
#define MULIB_SCRAPE_VALIDATE_H
#include "mulib-scrape-provenance.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
  MULIB_SCRAPE_V_STRING,
  MULIB_SCRAPE_V_NUMBER,
  MULIB_SCRAPE_V_INTEGER,
  MULIB_SCRAPE_V_BOOL,
  MULIB_SCRAPE_V_URL
} mulib_scrape_value_kind;
typedef struct {
  const char *name;
  mulib_scrape_value_kind kind;
  int required, evidence;
  size_t max_bytes;
  double min, max;
} mulib_scrape_field_spec;
typedef struct {
  const char *name, *value, *method;
  const mulib_scrape_provenance *proof;
  const unsigned char *parent;
} mulib_scrape_field_value;
typedef enum {
  MULIB_SCRAPE_VALID = 0,
  MULIB_SCRAPE_INVALID_SCHEMA,
  MULIB_SCRAPE_UNKNOWN_FIELD,
  MULIB_SCRAPE_DUPLICATE_FIELD,
  MULIB_SCRAPE_MISSING_FIELD,
  MULIB_SCRAPE_INVALID_VALUE,
  MULIB_SCRAPE_INVALID_EVIDENCE
} mulib_scrape_validation;
#ifdef __cplusplus
mulib_scrape_validation
mulib_scrape_validate_fields(const mulib_scrape_field_spec *, size_t,
                             const mulib_scrape_field_value *, size_t, msk_view,
                             size_t *);
}
#else
#include <errno.h>
#ifdef MULIB_SCRAPE_VALIDATE_EXTERN
#define MSK_VALIDATE_API
#else
#define MSK_VALIDATE_API static inline
#endif
static inline int msk_decimal(const char *v, int integer) {
  size_t i = 0;
  if (v[i] == '-')
    i++;
  size_t a = i;
  while (v[i] >= '0' && v[i] <= '9')
    i++;
  if (i == a)
    return 0;
  if (!integer && v[i] == '.') {
    i++;
    a = i;
    while (v[i] >= '0' && v[i] <= '9')
      i++;
    if (i == a)
      return 0;
  }
  if (!integer && (v[i] == 'e' || v[i] == 'E')) {
    i++;
    if (v[i] == '+' || v[i] == '-')
      i++;
    a = i;
    while (v[i] >= '0' && v[i] <= '9')
      i++;
    if (i == a)
      return 0;
  }
  return !v[i];
}
MSK_VALIDATE_API mulib_scrape_validation mulib_scrape_validate_fields(
    const mulib_scrape_field_spec *spec, size_t ns,
    const mulib_scrape_field_value *v, size_t nv, msk_view doc, size_t *bad) {
  if ((!spec && ns) || (!v && nv) || ns > 10000 || nv > 10000)
    return MULIB_SCRAPE_INVALID_SCHEMA;
  for (size_t i = 0; i < ns; i++) {
    if (bad)
      *bad = i;
    if (!spec[i].name || !*spec[i].name ||
        spec[i].kind < MULIB_SCRAPE_V_STRING ||
        spec[i].kind > MULIB_SCRAPE_V_URL || !isfinite(spec[i].min) ||
        !isfinite(spec[i].max) || spec[i].min > spec[i].max)
      return MULIB_SCRAPE_INVALID_SCHEMA;
    for (size_t j = 0; j < i; j++)
      if (!strcmp(spec[i].name, spec[j].name))
        return MULIB_SCRAPE_INVALID_SCHEMA;
  }
  for (size_t i = 0; i < nv; i++) {
    if (bad)
      *bad = i;
    if (!v[i].name)
      return MULIB_SCRAPE_UNKNOWN_FIELD;
    size_t j = 0;
    while (j < ns && strcmp(spec[j].name, v[i].name))
      j++;
    if (j == ns)
      return MULIB_SCRAPE_UNKNOWN_FIELD;
    for (size_t k = 0; k < i; k++)
      if (!strcmp(v[k].name, v[i].name))
        return MULIB_SCRAPE_DUPLICATE_FIELD;
    const mulib_scrape_field_spec *s = &spec[j];
    const char *x = v[i].value;
    if (!x || !msk_valid_utf8(msk_v(x)) || strlen(x) > s->max_bytes ||
        (s->required && !*x))
      return MULIB_SCRAPE_INVALID_VALUE;
    if (s->kind == MULIB_SCRAPE_V_BOOL && strcmp(x, "true") &&
        strcmp(x, "false"))
      return MULIB_SCRAPE_INVALID_VALUE;
    if (s->kind == MULIB_SCRAPE_V_URL && !msk_origin(x, NULL, NULL, NULL))
      return MULIB_SCRAPE_INVALID_VALUE;
    if (s->kind == MULIB_SCRAPE_V_NUMBER || s->kind == MULIB_SCRAPE_V_INTEGER) {
      if (!msk_decimal(x, s->kind == MULIB_SCRAPE_V_INTEGER))
        return MULIB_SCRAPE_INVALID_VALUE;
      char *end;
      errno = 0;
      if (s->kind == MULIB_SCRAPE_V_INTEGER) {
        (void)strtoll(x, &end, 10);
        if (errno || *end)
          return MULIB_SCRAPE_INVALID_VALUE;
        errno = 0;
      }
      double y = strtod(x, &end);
      if (errno || *end || !isfinite(y) || y < s->min || y > s->max)
        return MULIB_SCRAPE_INVALID_VALUE;
    }
    if (s->evidence || v[i].proof) {
      if (!v[i].proof || !v[i].method ||
          !mulib_scrape_provenance_verify(doc, msk_v(v[i].name),
                                          msk_v(v[i].method), v[i].parent,
                                          v[i].proof))
        return MULIB_SCRAPE_INVALID_EVIDENCE; /* Exact source match. Transformed
                                                 evidence requires separate
                                                 trusted validator. */
      if (!msk_eq(msk_v(x),
                  (msk_view){doc.p + v[i].proof->offset, v[i].proof->length}))
        return MULIB_SCRAPE_INVALID_EVIDENCE;
    }
  }
  for (size_t i = 0; i < ns; i++)
    if (spec[i].required) {
      size_t j = 0;
      while (j < nv && strcmp(spec[i].name, v[j].name))
        j++;
      if (j == nv) {
        if (bad)
          *bad = i;
        return MULIB_SCRAPE_MISSING_FIELD;
      }
    }
  return MULIB_SCRAPE_VALID;
}
#undef MSK_VALIDATE_API
#endif /* __cplusplus */
#endif
