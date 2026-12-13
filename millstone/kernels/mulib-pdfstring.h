/** @file mulib-pdfstring.h
 * @brief Encode and decode complete PDF literal and hexadecimal strings.
 * Define MULIB_IMPL_PDFSTRING and MULIB_IMPL_TYPECORE once.
 */
#ifndef MULIB_PDFSTRING_H
#define MULIB_PDFSTRING_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfstring_encode_literal(const void *bytes, size_t length, mulib_typecore_buf_t *out);
int mulib_pdfstring_encode_hex(const void *bytes, size_t length, mulib_typecore_buf_t *out);
int mulib_pdfstring_decode(const char *text, size_t length, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFSTRING) && !defined(MULIB_PDFSTRING_IMPLEMENTED)
#define MULIB_PDFSTRING_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_pdfstring_hex_(unsigned c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    return -1;
}
static int mulib_pdfstring_space_(unsigned c)
{
    return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32;
}
static int mulib_pdfstring_encode_(const void *bytes, size_t n,
                                   mulib_typecore_buf_t *out, int hexmode)
{
    static const char hex[] = "0123456789ABCDEF";
    const unsigned char *s = (const unsigned char *)bytes;
    mulib_typecore_buf_t tmp = {0};
    size_t i;
    int ok = 0;
    if (!out || (!s && n) || !mulib_typecore_reserve(out, 0)) return 0;
    if (!mulib_typecore_byte(&tmp, hexmode ? '<' : '(')) goto done;
    for (i = 0; i < n; ++i) {
        unsigned c = s[i];
        if (hexmode) {
            unsigned char pair[2] = {(unsigned char)hex[c >> 4], (unsigned char)hex[c & 15]};
            if (!mulib_typecore_append(&tmp, pair, 2)) goto done;
        } else if (c == '(' || c == ')' || c == '\\') {
            unsigned char pair[2] = {'\\', (unsigned char)c};
            if (!mulib_typecore_append(&tmp, pair, 2)) goto done;
        } else if (c < 32 || c > 126) {
            unsigned char oct[4] = {'\\', (unsigned char)('0' + (c >> 6)),
                                    (unsigned char)('0' + ((c >> 3) & 7)),
                                    (unsigned char)('0' + (c & 7))};
            if (!mulib_typecore_append(&tmp, oct, 4)) goto done;
        } else if (!mulib_typecore_byte(&tmp, c)) goto done;
    }
    if (!mulib_typecore_byte(&tmp, hexmode ? '>' : ')')) goto done;
    ok = mulib_typecore_append(out, tmp.data, tmp.size);
done:
    mulib_typecore_free(&tmp);
    return ok;
}
int mulib_pdfstring_encode_literal(const void *s, size_t n, mulib_typecore_buf_t *out)
{ return mulib_pdfstring_encode_(s, n, out, 0); }
int mulib_pdfstring_encode_hex(const void *s, size_t n, mulib_typecore_buf_t *out)
{ return mulib_pdfstring_encode_(s, n, out, 1); }
int mulib_pdfstring_decode(const char *text, size_t n, mulib_typecore_buf_t *out)
{
    const unsigned char *s = (const unsigned char *)text;
    mulib_typecore_buf_t tmp = {0};
    size_t i, depth = 1;
    int ok = 0, high = -1;
    if (!out || !s || n < 2 || !mulib_typecore_reserve(out, 0)) return 0;
    if (s[0] == '<') {
        for (i = 1; i < n && s[i] != '>'; ++i) {
            int v;
            if (mulib_pdfstring_space_(s[i])) continue;
            v = mulib_pdfstring_hex_(s[i]);
            if (v < 0) goto done;
            if (high < 0) high = v;
            else {
                if (!mulib_typecore_byte(&tmp, (unsigned)(high * 16 + v))) goto done;
                high = -1;
            }
        }
        if (i != n - 1 || s[i] != '>') goto done;
        if (high >= 0 && !mulib_typecore_byte(&tmp, (unsigned)(high * 16))) goto done;
    } else if (s[0] == '(') {
        for (i = 1; i < n; ++i) {
            unsigned c = s[i];
            if (c == ')') {
                if (--depth == 0) break;
            } else if (c == '(') {
                ++depth;
            } else if (c == '\\') {
                unsigned j;
                if (++i == n) goto done;
                c = s[i];
                if (c == '\r' || c == '\n') {
                    if (c == '\r' && i + 1 < n && s[i+1] == '\n') ++i;
                    continue;
                }
                if (c >= '0' && c <= '7') {
                    c -= '0';
                    for (j = 1; j < 3 && i + 1 < n && s[i+1] >= '0' && s[i+1] <= '7'; ++j)
                        c = c * 8 + (unsigned)(s[++i] - '0');
                    c &= 255;
                } else if (c == 'n') c = '\n';
                else if (c == 'r') c = '\r';
                else if (c == 't') c = '\t';
                else if (c == 'b') c = '\b';
                else if (c == 'f') c = '\f';
            } else if (c == '\r') {
                if (i + 1 < n && s[i+1] == '\n') ++i;
                c = '\n';
            }
            if (!mulib_typecore_byte(&tmp, c)) goto done;
        }
        if (depth || i != n - 1) goto done;
    } else goto done;
    ok = mulib_typecore_append(out, tmp.data, tmp.size);
done:
    mulib_typecore_free(&tmp);
    return ok;
}
#ifdef __cplusplus
}
#endif
#endif
