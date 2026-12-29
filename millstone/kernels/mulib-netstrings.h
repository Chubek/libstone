/** @file mulib-netstrings.h
 * @brief Binary-safe netstrings (decimal length, colon, bytes, comma).
 * Define MULIB_IMPL_NETSTRINGS in one C11 translation unit. */
#ifndef MULIB_NETSTRINGS_H
#define MULIB_NETSTRINGS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Prefix reader: 1 complete, 0 need more, -1 malformed, -2 size limit.
 * A zero limit denotes 16 MiB. Output is borrowed. On failure all outputs
 * stay unchanged; consumed counts the complete netstring when successful. */
int mulib_netstrings_read(const void *src, size_t length, size_t limit,
    const unsigned char **payload, size_t *payload_length, size_t *consumed);
/* Exact frame size, including the length and delimiters. 0 on overflow. */
size_t mulib_netstrings_size(size_t payload_length);
/* Encode to caller storage (no terminating NUL). Source and destination
 * may overlap. 1 success, -1 invalid, -2 insufficient capacity
 * or arithmetic overflow. No output modifications on error. */
int mulib_netstrings_write(const void *payload, size_t length,
    void *dst, size_t capacity, size_t *written);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NETSTRINGS) && !defined(MULIB_NETSTRINGS_IMPLEMENTED)
#define MULIB_NETSTRINGS_IMPLEMENTED
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_netstrings_read(const void *src, size_t n, size_t limit,
    const unsigned char **payload, size_t *length, size_t *consumed)
{
    const unsigned char *p = (const unsigned char *)src;
    size_t i = 0, v = 0;
    if ((!p && n) || !payload || !length || !consumed) return -1;
    if (!limit) limit = 16u * 1024u * 1024u;
    if (!n) return 0;
    if (p[0] < '0' || p[0] > '9') return -1;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        unsigned digit = p[i] - '0';
        if (i && p[0] == '0') return -1;
        if (digit > limit || v > (limit - digit) / 10) return -2;
        v = v * 10 + digit;
        ++i;
    }
    if (i == n) return 0;
    if (p[i++] != ':') return -1;
    if (v >= n - i) return 0;
    if (p[i + v] != ',') return -1;
    *payload = p + i; *length = v; *consumed = i + v + 1;
    return 1;
}
size_t mulib_netstrings_size(size_t n)
{
    size_t overhead = 3;
    for (size_t v = n; v >= 10; v /= 10) ++overhead;
    return n <= SIZE_MAX - overhead ? n + overhead : 0;
}
int mulib_netstrings_write(const void *src, size_t n, void *dst,
    size_t cap, size_t *written)
{
    unsigned char *p = (unsigned char *)dst;
    if ((!src && n) || !p || !written) return -1;
    size_t size = mulib_netstrings_size(n);
    if (!size || size > cap) return -2;
    size_t colon = size - n - 2;
    if (n) memmove(p + colon + 1, src, n);
    p[colon] = ':';
    for (size_t i = colon, v = n; i;) {
        p[--i] = (unsigned char)('0' + v % 10);
        v /= 10;
    }
    p[size - 1] = ',';
    *written = size;
    return 1;
}
#ifdef __cplusplus
}
#endif
#endif
