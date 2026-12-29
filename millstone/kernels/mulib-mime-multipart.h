/** @file mulib-mime-multipart.h
 * @brief Binary-safe RFC 2046 multipart boundary and raw MIME part headers.
 * Define MULIB_IMPL_MIME_MULTIPART and MULIB_IMPL_BUFFER once.
 * Handles generic multipart/mixed etc., not only HTTP form-data. */
#ifndef MULIB_MIME_MULTIPART_H
#define MULIB_MIME_MULTIPART_H
#include "mulib-buffer.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const unsigned char *headers; /* raw header lines, including each CRLF */
    size_t header_length;
    const unsigned char *body;
    size_t body_length;
} mulib_mime_multipart_part;
typedef struct {
    const unsigned char *input;
    const char *boundary;
    size_t length, boundary_length, offset, max_headers;
    int state; /* private, do not change */
} mulib_mime_multipart_t;
/* Boundary is borrowed, 1..70 RFC 2046 bchars, no trailing space.
 * Input is complete and borrowed. max_headers=0 selects 32 KiB.
 * Preamble and epilogue are ignored. CRLF boundary syntax is mandatory. */
int mulib_mime_multipart_init(mulib_mime_multipart_t *s,const char *boundary,
    const void *input,size_t length,size_t max_headers);
/* 1 borrowed part, 0 end, -1 invalid/truncated, -2 header limit.
 * Cursor and output unchanged on error. Content-Transfer-Encoding and
 * recursively nested parts are caller responsibilities. */
int mulib_mime_multipart_next(mulib_mime_multipart_t *s,
    mulib_mime_multipart_part *out);
/* Append complete body with closing delimiter; limit bounds total new bytes
 * (0=16 MiB). Each part includes raw, validated, CRLF-terminated header
 * lines. Reject delimiter line collisions in part body. No header rewriting. */
int mulib_mime_multipart_write(mulib_buffer_t *out,const char *boundary,
    const mulib_mime_multipart_part *parts,size_t count,size_t limit);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MIME_MULTIPART) && !defined(MULIB_MIME_MULTIPART_IMPLEMENTED)
#define MULIB_MIME_MULTIPART_IMPLEMENTED
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static size_t mulib_mime_mp_boundary_(const char *b)
{
    size_t n = 0;
    if (!b) return 0;
    for (; n < 71 && b[n]; ++n) {
        unsigned c = (unsigned char)b[n];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || strchr("'()+_,-./:=? ", (int)c))) return 0;
    }
    return n && n <= 70 && b[n-1] != ' ' ? n : 0;
}
static size_t mulib_mime_mp_eol_(const unsigned char *p,size_t n,size_t i)
{
    for (; i < n; ++i) if (p[i] == '\r' && n - i >= 2 && p[i+1] == '\n') return i;
    return n;
}
/* Returns 1 normal delimiter, 2 final delimiter, 0 not a delimiter. */
static int mulib_mime_mp_delim_(const unsigned char *p,size_t n,size_t i,
    const char *b,size_t bn,size_t *end)
{
    int kind = 1;
    if (i > n || n-i < bn+2 || p[i] != '-' || p[i+1] != '-' ||
        memcmp(p+i+2,b,bn)) return 0;
    i += bn+2;
    if (n-i >= 2 && p[i] == '-' && p[i+1] == '-') { i += 2; kind = 2; }
    while (i < n && (p[i] == ' ' || p[i] == '\t')) ++i;
    if (i == n && kind == 2) { *end = i; return kind; }
    if (n-i < 2 || p[i] != '\r' || p[i+1] != '\n') return 0;
    *end = i+2; return kind;
}
static int mulib_mime_mp_headers_(const unsigned char *p,size_t n)
{
    int prior = 0;
    if (!p && n) return 0;
    for (size_t i = 0; i < n;) {
        size_t e = mulib_mime_mp_eol_(p,n,i);
        if (e == n || e == i) return 0;
        if (p[i] == ' ' || p[i] == '\t') {
            if (!prior) return 0;
        } else {
            size_t k = i;
            while (k < e && p[k] != ':') {
                /* RFC5322 ftext excludes ':' and controls. */
                if (p[k] < 33 || p[k] > 126) return 0;
                ++k;
            }
            if (k == i || k == e) return 0;
            prior = 1;
        }
        for (size_t k = i; k < e; ++k)
            if ((p[k] < 32 && p[k] != '\t') || p[k] >= 127) return 0;
        i = e + 2;
    }
    return 1;
}
int mulib_mime_multipart_init(mulib_mime_multipart_t *s,const char *b,
    const void *p,size_t n,size_t max)
{
    size_t bn = mulib_mime_mp_boundary_(b);
    if (!s || !bn || (!p && n)) return 0;
    s->input = (const unsigned char *)p; s->boundary = b;
    s->length = n; s->boundary_length = bn; s->offset = 0; s->state = 0;
    s->max_headers = max ? max : 32768;
    return 1;
}
int mulib_mime_multipart_next(mulib_mime_multipart_t *s,mulib_mime_multipart_part *out)
{
    if (!s || !out || !s->boundary || !s->boundary_length || s->boundary_length > 70 ||
        s->offset > s->length || (!s->input && s->length)) return -1;
    if (s->state == 2) return 0;
    size_t i = s->offset, n = s->length, end = 0;
    const unsigned char *p = s->input;
    if (s->state == 0) {
        /* Locate the first delimiter at the beginning of a CRLF line. */
        int found = 0;
        while (i < n) {
            found = mulib_mime_mp_delim_(p,n,i,s->boundary,s->boundary_length,&end);
            if (found) break;
            size_t e = mulib_mime_mp_eol_(p,n,i);
            if (e == n) return -1;
            i = e+2;
        }
        if (found != 1) return -1; /* multipart must contain at least one part */
        i = end;
    } else if (s->state != 1) return -1;
    size_t hstart = i, hend = i;
    /* Search blank separator within bounded header range only. */
    while (i < n) {
        size_t avail = n-i;
        size_t allowed = s->max_headers >= i-hstart ? s->max_headers-(i-hstart) : 0;
        size_t scan = avail;
        if (allowed < SIZE_MAX-2 && scan > allowed+2) scan = allowed+2;
        size_t e = mulib_mime_mp_eol_(p+i,scan,0);
        if (e == scan) return scan < avail ? -2 : -1;
        if (!e) { hend = i; i += 2; break; }
        if (e > allowed || allowed-e < 2) return -2;
        i += e+2;
    }
    if (i == n || !mulib_mime_mp_headers_(p+hstart,hend-hstart)) return -1;
    size_t start = i;
    /* A delimiter line is preceded by CRLF; that CRLF belongs to delimiter,
     * not the encapsulated body. */
    while (i < n) {
        size_t e = mulib_mime_mp_eol_(p,n,i);
        if (e == n) return -1;
        int kind = mulib_mime_mp_delim_(p,n,e+2,s->boundary,s->boundary_length,&end);
        if (kind) {
            mulib_mime_multipart_part part;
            part.headers = p+hstart; part.header_length = hend-hstart;
            part.body = p+start; part.body_length = e-start;
            *out = part; s->offset = end; s->state = kind;
            return 1;
        }
        i = e+2;
    }
    return -1;
}
static int mulib_mime_mp_append_(mulib_buffer_t *b,const void *p,size_t n,size_t limit)
{
    return b->length <= limit && n <= limit-b->length && mulib_buffer_append(b,p,n);
}
/* The writer supplies a CRLF after the body, so end-of-body also terminates
 * a potential delimiter line. A mere boundary prefix is not a delimiter. */
static int mulib_mime_mp_collision_(const unsigned char *p,size_t n,size_t i,
    const char *b,size_t bn)
{
    if (n-i < bn+2 || p[i] != '-' || p[i+1] != '-' ||
        memcmp(p+i+2,b,bn)) return 0;
    i += bn+2;
    if (n-i >= 2 && p[i] == '-' && p[i+1] == '-') i += 2;
    while (i < n && (p[i] == ' ' || p[i] == '\t')) ++i;
    return i == n || (n-i >= 2 && p[i] == '\r' && p[i+1] == '\n');
}
int mulib_mime_multipart_write(mulib_buffer_t *out,const char *bound,
    const mulib_mime_multipart_part *parts,size_t count,size_t limit)
{
    size_t bn = mulib_mime_mp_boundary_(bound);
    if (!out || !bn || !parts || !count) return 0;
    if (!limit) limit = 16u * 1024u * 1024u;
    mulib_buffer_t b; mulib_buffer_init(&b);
    int ok = 1;
    for (size_t i = 0; i < count && ok; ++i) {
        const mulib_mime_multipart_part *part = parts+i;
        const unsigned char *p = part->body;
        size_t n = part->body_length;
        if ((!p && n) || n > limit || part->header_length > limit ||
            !mulib_mime_mp_headers_(part->headers,part->header_length)) { ok = 0; break; }
        /* Reject delimiter lines, including those completed by the CRLF
         * appended after the payload. */
        for (size_t j = 0; j < n;) {
            if (mulib_mime_mp_collision_(p,n,j,bound,bn)) { ok = 0; break; }
            size_t e = mulib_mime_mp_eol_(p,n,j);
            if (e == n) break;
            j = e+2;
        }
        if (ok) ok =
            mulib_mime_mp_append_(&b,"--",2,limit) &&
            mulib_mime_mp_append_(&b,bound,bn,limit) &&
            mulib_mime_mp_append_(&b,"\r\n",2,limit) &&
            mulib_mime_mp_append_(&b,part->headers,part->header_length,limit) &&
            mulib_mime_mp_append_(&b,"\r\n",2,limit) &&
            mulib_mime_mp_append_(&b,p,n,limit) &&
            mulib_mime_mp_append_(&b,"\r\n",2,limit);
    }
    if (ok) ok = mulib_mime_mp_append_(&b,"--",2,limit) &&
        mulib_mime_mp_append_(&b,bound,bn,limit) &&
        mulib_mime_mp_append_(&b,"--\r\n",4,limit) &&
        mulib_buffer_append(out,b.data,b.length);
    mulib_buffer_free(&b);
    return ok;
}
#ifdef __cplusplus
}
#endif
#endif
