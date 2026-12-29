/** @file mulib-cobs.h
 * @brief Consistent Overhead Byte Stuffing, binary payloads terminated by zero.
 * Define MULIB_IMPL_COBS in one C11 translation unit. */
#ifndef MULIB_COBS_H
#define MULIB_COBS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Bounds include trailing zero. 0 indicates overflow. */
size_t mulib_cobs_bound(size_t payload_length);
/* 1 success, -1 invalid, -2 capacity/overflow. Input and output must not
 * overlap. Actual output length, including delimiter, is returned. */
int mulib_cobs_write(const void *src, size_t length, void *dst,
    size_t capacity, size_t *written);
/* Prefix decode, requiring trailing zero: 1 complete, 0 incomplete,
 * -1 malformed, -2 size/capacity limit. Output and counts unchanged on
 * error. A zero limit selects 16 MiB of decoded data. For in-place decoding
 * dst may equal src; otherwise the ranges must not overlap. */
int mulib_cobs_read(const void *src, size_t length, size_t limit,
    void *dst, size_t capacity, size_t *written, size_t *consumed);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_COBS) && !defined(MULIB_COBS_IMPLEMENTED)
#define MULIB_COBS_IMPLEMENTED
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
size_t mulib_cobs_bound(size_t n)
{
    if (n / 254 + 2 > SIZE_MAX - n) return 0;
    return n + n / 254 + 2;
}
int mulib_cobs_write(const void *src, size_t n, void *dst, size_t cap, size_t *written)
{
    const unsigned char *p = (const unsigned char *)src;
    unsigned char *q = (unsigned char *)dst;
    size_t need = 2, run = 0;
    if ((!p && n) || !q || !written) return -1;
    if (!mulib_cobs_bound(n)) return -2;
    /* Compute exact capacity first. A full nonzero block starts a new code. */
    for (size_t i = 0; i < n; ++i) {
        ++need;
        if (!p[i]) run = 0;
        else if (++run == 254) { ++need; run = 0; }
    }
    if (cap < need) return -2;
    size_t codepos = 0, o = 1;
    unsigned code = 1;
    for (size_t i = 0; i < n; ++i) {
        if (!p[i]) {
            q[codepos] = (unsigned char)code; codepos = o++; code = 1;
        } else {
            q[o++] = p[i];
            if (++code == 255) {
                q[codepos] = 255; codepos = o++; code = 1;
            }
        }
    }
    q[codepos] = (unsigned char)code;
    q[o++] = 0;
    *written = o;
    return 1;
}
int mulib_cobs_read(const void *src, size_t n, size_t limit, void *dst,
    size_t cap, size_t *written, size_t *consumed)
{
    const unsigned char *p = (const unsigned char *)src;
    unsigned char *q = (unsigned char *)dst;
    size_t len = 0, end = 0;
    if ((!p && n) || (!q && cap) || !written || !consumed) return -1;
    if (!limit) limit = 16u * 1024u * 1024u;
    size_t maxwire = mulib_cobs_bound(limit);
    if (!maxwire) maxwire = SIZE_MAX;
    while (end < n && end < maxwire && p[end]) ++end;
    if (end == maxwire) return -2;
    if (end == n) return 0;
    if (!end) return -1;
    /* Pass one verifies the encoded block boundaries before any write. */
    for (size_t i = 0; i < end;) {
        unsigned code = p[i++];
        size_t k = code - 1u;
        if (k > end - i) return -1;
        i += k;
        k += (code != 255 && i < end);
        if (len > limit || k > limit - len) return -2;
        len += k;
    }
    if (len > cap) return -2;
    for (size_t i = 0, o = 0; i < end;) {
        unsigned code = p[i++];
        size_t k = code - 1u;
        if (k) memmove(q + o, p + i, k);
        i += k; o += k;
        if (code != 255 && i < end) q[o++] = 0;
    }
    *written = len; *consumed = end + 1;
    return 1;
}
#ifdef __cplusplus
}
#endif
#endif
