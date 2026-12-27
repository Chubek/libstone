/** @file mulib-cbor-seq.h
 * @brief RFC 8742 CBOR sequences (concatenated self-delimiting data items).
 * Uses the native CBOR wire scanner with its documented supported features.
 * Define MULIB_IMPL_CBOR_SEQ in one translation unit. */
#ifndef MULIB_CBOR_SEQ_H
#define MULIB_CBOR_SEQ_H
#include "mulib-cbor-native.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    mulib_bin_cursor cursor;
    size_t max_item;
} mulib_cbor_seq_t;
/* Complete input is borrowed. Zero max_item selects 16 MiB. */
int mulib_cbor_seq_init(mulib_cbor_seq_t *seq, const void *input,
    size_t length, size_t max_item);
/* 1 borrowed item, 0 EOF, -1 malformed/truncated/unsupported/oversize item.
 * Cursor and output unchanged on error. No arbitrary resynchronization. */
int mulib_cbor_seq_next(mulib_cbor_seq_t *seq, mulib_bin_item *item);
/* Append exactly one validated wire item, preserving bytes. 1/0 success/error. */
int mulib_cbor_seq_append(mulib_buffer_t *out, const void *item,
    size_t length, size_t max_item);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CBOR_SEQ) && !defined(MULIB_CBOR_SEQ_IMPLEMENTED)
#define MULIB_CBOR_SEQ_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_cbor_seq_init(mulib_cbor_seq_t *s, const void *p, size_t n, size_t max)
{
    if (!s || (!p && n)) return 0;
    s->cursor = mulib_bin_cursor_make(p,n);
    s->max_item = max ? max : 16u * 1024u * 1024u;
    return 1;
}
int mulib_cbor_seq_next(mulib_cbor_seq_t *s, mulib_bin_item *out)
{
    if (!s || !out || !s->max_item || s->cursor.offset > s->cursor.input.length ||
        (!s->cursor.input.data && s->cursor.input.length)) return -1;
    size_t n = mulib_bin_remaining(&s->cursor);
    if (!n) return 0;
    if (n > s->max_item) n = s->max_item;
    mulib_bin_cursor cur = mulib_bin_cursor_make(s->cursor.input.data + s->cursor.offset,n);
    mulib_bin_item item;
    if (!mulib_cbor_native_next(&cur,&item)) return -1;
    *out = item; s->cursor.offset += cur.offset;
    return 1;
}
int mulib_cbor_seq_append(mulib_buffer_t *out, const void *p,size_t n,size_t max)
{
    if (!max) max = 16u * 1024u * 1024u;
    return out && n && n <= max && mulib_cbor_native_validate(p,n)
        && mulib_buffer_append(out,p,n);
}
#ifdef __cplusplus
}
#endif
#endif
