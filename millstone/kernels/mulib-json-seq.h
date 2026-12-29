/** @file mulib-json-seq.h
 * @brief Strict RFC 7464 JSON text sequence and NDJSON record codec.
 * Define MULIB_IMPL_JSON_SEQ plus JSON and BUFFER dependencies once.
 * Parses a bounded complete sequence. Does not resynchronize errors. */
#ifndef MULIB_JSON_SEQ_H
#define MULIB_JSON_SEQ_H
#include "mulib-json.h"
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    MULIB_JSON_SEQ_RS = 1, /* record separator 0x1e, JSON text, LF */
    MULIB_JSON_SEQ_NDJSON = 2 /* one JSON value followed by LF */
} mulib_json_seq_format;
typedef struct {
    const unsigned char *data;
    size_t length, offset, max_record;
    mulib_json_seq_format format;
} mulib_json_seq_t;
/* Complete input is borrowed. Zero max_record selects 16 MiB. */
int mulib_json_seq_init(mulib_json_seq_t *seq, mulib_json_seq_format format,
    const void *data, size_t length, size_t max_record);
/* 1 valid owned JSON value, 0 EOF, -1 malformed, -2 record limit.
 * Both cursor and output stay unchanged on failure. RFC7464 profile
 * requires LF after each JSON record including the last; NDJSON accepts
 * CRLF but rejects blank or unterminated records. */
int mulib_json_seq_next(mulib_json_seq_t *seq, mulib_json_t **value,
    mulib_json_error_t *error);
/* Append compact JSON text framed according to format. 1 success, 0 error.
 * Output length remains unchanged on failure. */
int mulib_json_seq_append(mulib_json_seq_format format,
    const mulib_json_t *value, size_t max_record, mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JSON_SEQ) && !defined(MULIB_JSON_SEQ_IMPLEMENTED)
#define MULIB_JSON_SEQ_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_json_seq_init(mulib_json_seq_t *s, mulib_json_seq_format f,
    const void *p, size_t n, size_t max)
{
    if (!s || (!p && n) || (f != MULIB_JSON_SEQ_RS && f != MULIB_JSON_SEQ_NDJSON)) return 0;
    s->data = (const unsigned char *)p; s->length = n; s->offset = 0;
    s->max_record = max ? max : 16u * 1024u * 1024u; s->format = f;
    return 1;
}
int mulib_json_seq_next(mulib_json_seq_t *s, mulib_json_t **out, mulib_json_error_t *err)
{
    if (!s || !out || (!s->data && s->length) || s->offset > s->length ||
        !s->max_record || (s->format != MULIB_JSON_SEQ_RS && s->format != MULIB_JSON_SEQ_NDJSON)) return -1;
    if (s->offset == s->length) return 0;
    size_t start = s->offset, end, n;
    const unsigned char *p = s->data;
    if (s->format == MULIB_JSON_SEQ_RS) {
        if (p[start++] != 0x1e) return -1;
        end = start;
        while (end < s->length && p[end] != 0x1e) {
            if (end - start > s->max_record) return -2;
            ++end;
        }
        if (end == start) return -1;
        n = end - start - (p[end - 1] == '\n');
        if (n > s->max_record) return -2;
        if (p[end - 1] != '\n') return -1;
    } else {
        end = start;
        while (end < s->length && p[end] != '\n') {
            if (end - start > s->max_record) return -2;
            ++end;
        }
        n = end - start;
        if (end == s->length) return n > s->max_record ? -2 : -1;
        if (n && p[end - 1] == '\r') --n;
        if (n > s->max_record) return -2;
        if (memchr(p + start, '\r', n)) return -1;
        ++end;
    }
    mulib_json_t *v = mulib_json_parse((const char *)p + start, n, err);
    if (!v) return -1;
    *out = v; s->offset = end;
    return 1;
}
int mulib_json_seq_append(mulib_json_seq_format f, const mulib_json_t *v,
    size_t max, mulib_buffer_t *out)
{
    if (!out || !v || (f != MULIB_JSON_SEQ_RS && f != MULIB_JSON_SEQ_NDJSON)) return 0;
    if (!max) max = 16u * 1024u * 1024u;
    char *s = mulib_json_stringify(v, 0);
    if (!s) return 0;
    size_t n = strlen(s), prior = out->length;
    unsigned char rs = 0x1e, lf = '\n';
    int ok = n <= max &&
        (f != MULIB_JSON_SEQ_RS || mulib_buffer_append(out, &rs, 1)) &&
        mulib_buffer_append(out, s, n) && mulib_buffer_append(out, &lf, 1);
    if (!ok) out->length = prior;
    free(s);
    return ok;
}
#ifdef __cplusplus
}
#endif
#endif
