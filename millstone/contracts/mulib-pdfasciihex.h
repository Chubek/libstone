/** @file mulib-pdfasciihex.h
 * @brief PDF ASCIIHexDecode filter encoding and decoding.
 * Define MULIB_IMPL_PDFASCIIHEX and MULIB_IMPL_TYPECORE once.
 * See manual/mulib-pdfasciihex.md for contracts and limitations.
 */
#ifndef MULIB_PDFASCIIHEX_H
#define MULIB_PDFASCIIHEX_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfasciihex_encode(const void *data, size_t length, mulib_typecore_buf_t *out);
int mulib_pdfasciihex_decode(const void *data, size_t length, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFASCIIHEX) && !defined(MULIB_PDFASCIIHEX_IMPLEMENTED)
#define MULIB_PDFASCIIHEX_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_pdfasciihex_digit_(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
static int mulib_pdfasciihex_space_(unsigned char c)
{
    return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32;
}
int mulib_pdfasciihex_encode(const void *data, size_t length, mulib_typecore_buf_t *out)
{
    static const char hex[] = "0123456789ABCDEF";
    const unsigned char *s = (const unsigned char *)data;
    mulib_typecore_buf_t tmp = {0};
    int ok;
    if (!out || (!data && length) || length > (SIZE_MAX - 1) / 2) return 0;
    if (!mulib_typecore_reserve(&tmp, length * 2 + 1)) return 0;
    for (size_t i = 0; i < length; ++i) {
        tmp.data[tmp.size++] = (unsigned char)hex[s[i] >> 4];
        tmp.data[tmp.size++] = (unsigned char)hex[s[i] & 15];
    }
    tmp.data[tmp.size++] = '>';
    ok = mulib_typecore_append(out, tmp.data, tmp.size);
    mulib_typecore_free(&tmp);
    return ok;
}
int mulib_pdfasciihex_decode(const void *data, size_t length, mulib_typecore_buf_t *out)
{
    const unsigned char *s = (const unsigned char *)data;
    mulib_typecore_buf_t tmp = {0};
    size_t digits = 0, end = 0;
    int found = 0, high = -1, ok;
    if (!out || (!data && length)) return 0;
    for (size_t i = 0; i < length; ++i) {
        if (s[i] == '>') { found = 1; end = i; break; }
        if (mulib_pdfasciihex_space_(s[i])) continue;
        if (mulib_pdfasciihex_digit_(s[i]) < 0) return 0;
        ++digits;
    }
    if (!found) return 0;
    for (size_t i = end + 1; i < length; ++i)
        if (!mulib_pdfasciihex_space_(s[i])) return 0;
    if (!mulib_typecore_reserve(&tmp, digits / 2 + digits % 2)) return 0;
    for (size_t i = 0; i < end; ++i) {
        int v = mulib_pdfasciihex_digit_(s[i]);
        if (v < 0) continue;
        if (high < 0) high = v;
        else { tmp.data[tmp.size++] = (unsigned char)((high << 4) | v); high = -1; }
    }
    if (high >= 0) tmp.data[tmp.size++] = (unsigned char)(high << 4);
    ok = mulib_typecore_append(out, tmp.data, tmp.size);
    mulib_typecore_free(&tmp);
    return ok;
}
#ifdef __cplusplus
}
#endif
#endif
