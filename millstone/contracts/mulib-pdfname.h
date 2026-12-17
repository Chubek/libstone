/** @file mulib-pdfname.h
 * @brief Encode and decode complete PDF name objects.
 * Define MULIB_IMPL_PDFNAME and MULIB_IMPL_TYPECORE once.
 */
#ifndef MULIB_PDFNAME_H
#define MULIB_PDFNAME_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfname_encode(const void *bytes, size_t length, mulib_typecore_buf_t *out);
int mulib_pdfname_decode(const char *text, size_t length, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFNAME) && !defined(MULIB_PDFNAME_IMPLEMENTED)
#define MULIB_PDFNAME_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_pdfname_hex_(unsigned c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    return -1;
}
static int mulib_pdfname_regular_(unsigned c)
{
    return c != 0 && c != 9 && c != 10 && c != 12 && c != 13 && c != 32 &&
           c != '(' && c != ')' && c != '<' && c != '>' && c != '[' &&
           c != ']' && c != '{' && c != '}' && c != '/' && c != '%';
}
int mulib_pdfname_encode(const void *bytes, size_t n, mulib_typecore_buf_t *out)
{
    const unsigned char *s = (const unsigned char *)bytes;
    static const char hex[] = "0123456789ABCDEF";
    mulib_typecore_buf_t tmp = {0};
    size_t i;
    int ok = 0;
    if (!out || (!s && n) || !mulib_typecore_reserve(out, 0)) return 0;
    if (!mulib_typecore_byte(&tmp, '/')) goto done;
    for (i = 0; i < n; ++i) {
        unsigned c = s[i];
        if (!c) goto done;
        if (c >= 33 && c <= 126 && c != '#' && mulib_pdfname_regular_(c)) {
            if (!mulib_typecore_byte(&tmp, c)) goto done;
        } else {
            unsigned char esc[3] = {'#', (unsigned char)hex[c >> 4], (unsigned char)hex[c & 15]};
            if (!mulib_typecore_append(&tmp, esc, 3)) goto done;
        }
    }
    ok = mulib_typecore_append(out, tmp.data, tmp.size);
done:
    mulib_typecore_free(&tmp);
    return ok;
}
int mulib_pdfname_decode(const char *text, size_t n, mulib_typecore_buf_t *out)
{
    const unsigned char *s = (const unsigned char *)text;
    mulib_typecore_buf_t tmp = {0};
    size_t i;
    int ok = 0;
    if (!out || !s || !n || s[0] != '/' || !mulib_typecore_reserve(out, 0)) return 0;
    for (i = 1; i < n; ++i) {
        unsigned c = s[i];
        if (c == '#') {
            int a, b;
            if (n - i < 3 || (a = mulib_pdfname_hex_(s[i+1])) < 0 ||
                (b = mulib_pdfname_hex_(s[i+2])) < 0) goto done;
            c = (unsigned)(a * 16 + b);
            i += 2;
        } else if (!mulib_pdfname_regular_(c)) goto done;
        if (!c || !mulib_typecore_byte(&tmp, c)) goto done;
    }
    ok = mulib_typecore_append(out, tmp.data, tmp.size);
done:
    mulib_typecore_free(&tmp);
    return ok;
}
#ifdef __cplusplus
}
#endif
#endif
