/** @file mulib-pdfattach.h
 * @brief Emit embedded-file streams, file specifications and name-tree leaves.
 * Define MULIB_IMPL_PDFATTACH once, alongside MULIB_IMPL_TYPECORE.
 */
#ifndef MULIB_PDFATTACH_H
#define MULIB_PDFATTACH_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct mulib_pdfattach_entry {
    const char *name;          /* nonempty UTF-8 name-tree key */
    size_t filespec_object;    /* generation-zero indirect object number */
} mulib_pdfattach_entry_t;

/* Append a complete stream object body, with raw bytes and optional MIME type.
 * data may be NULL only if length is zero. mime may be NULL. */
int mulib_pdfattach_stream(const void *data, size_t length, const char *mime,
                           mulib_typecore_buf_t *out);
/* Append a file specification referring to the embedded stream object.
 * filename and optional description are UTF-8; filename must be nonempty. */
int mulib_pdfattach_filespec(const char *filename, const char *description,
                             size_t stream_object, mulib_typecore_buf_t *out);
/* Append a flat name-tree leaf. Keys must be strictly increasing by their
 * encoded UTF-16BE bytes, and must be unique. At least one entry is required. */
int mulib_pdfattach_names(const mulib_pdfattach_entry_t *entries, size_t count,
                          mulib_typecore_buf_t *out);

#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFATTACH) && !defined(MULIB_PDFATTACH_H_IMPLEMENTED)
#define MULIB_PDFATTACH_H_IMPLEMENTED
#include "detail/mulib-pdfemit.h"
#ifdef __cplusplus
extern "C" {
#endif

/* A MIME type is ASCII; escape PDF name delimiters and the escape character. */
static int
mulib_pdfattach_mime_(mulib_typecore_buf_t *b, const char *mime)
{
    const unsigned char *p = (const unsigned char *)mime;
    if (!*p || !mulib_typecore_byte(b, '/')) return 0;
    for (; *p; ++p) {
        unsigned c = *p;
        if (c <= 32 || c >= 127) return 0;
        if (c == '#' || c == '%' || c == '(' || c == ')' || c == '<' ||
            c == '>' || c == '[' || c == ']' || c == '{' || c == '}' ||
            c == '/') {
            if (!mulib_pdfemit_fmt(b, "#%02X", c)) return 0;
        } else if (!mulib_typecore_byte(b, c)) return 0;
    }
    return 1;
}

int
mulib_pdfattach_stream(const void *data, size_t length, const char *mime,
                       mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t b = {0};
    int ok;
    if (!out || (!data && length)) return 0;
    ok = mulib_pdfemit_fmt(&b, "<< /Type /EmbeddedFile /Length %zu", length) &&
         (!mime || (mulib_typecore_text(&b, " /Subtype ") &&
                    mulib_pdfattach_mime_(&b, mime))) &&
         mulib_typecore_text(&b, " >>\nstream\n") &&
         (!length || mulib_typecore_append(&b, data, length)) &&
         mulib_typecore_text(&b, "\nendstream");
    return mulib_pdfemit_finish(out, &b, ok);
}

int
mulib_pdfattach_filespec(const char *filename, const char *description,
                         size_t stream_object, mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t b = {0};
    int ok;
    if (!out || !filename || !*filename || !stream_object ||
        stream_object > 1000000) return 0;
    ok = mulib_typecore_text(&b, "<< /Type /Filespec /F ") &&
         mulib_pdfemit_string(&b, filename) &&
         mulib_typecore_text(&b, " /UF ") &&
         mulib_pdfemit_string(&b, filename) &&
         (!description || (mulib_typecore_text(&b, " /Desc ") &&
                           mulib_pdfemit_string(&b, description))) &&
         mulib_pdfemit_fmt(&b, " /EF << /F %zu 0 R /UF %zu 0 R >> >>",
                           stream_object, stream_object);
    return mulib_pdfemit_finish(out, &b, ok);
}

int
mulib_pdfattach_names(const mulib_pdfattach_entry_t *entries, size_t count,
                      mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t b = {0}, previous = {0}, key = {0};
    int ok = 1;
    if (!out || !entries || !count || count > 1000000) return 0;
    ok = mulib_typecore_text(&b, "<< /Names [");
    for (size_t i = 0; ok && i < count; ++i) {
        size_t common;
        int cmp;
        if (!entries[i].name || !*entries[i].name ||
            !entries[i].filespec_object || entries[i].filespec_object > 1000000) {
            ok = 0;
            break;
        }
        ok = mulib_pdfemit_string(&key, entries[i].name);
        if (!ok) break;
        /* Drop the trailing '>' before comparing hex digits, so prefixes sort
         * before longer strings just as the corresponding binary strings do. */
        common = previous.size < key.size ? previous.size : key.size;
        if (common) --common;
        cmp = common ? memcmp(previous.data, key.data, common) : 0;
        if (i && (cmp > 0 || (cmp == 0 && previous.size >= key.size))) {
            ok = 0;
            break;
        }
        ok = mulib_typecore_byte(&b, ' ') &&
             mulib_typecore_append(&b, key.data, key.size) &&
             mulib_pdfemit_fmt(&b, " %zu 0 R", entries[i].filespec_object);
        mulib_typecore_free(&previous);
        previous = key;
        memset(&key, 0, sizeof key);
    }
    if (ok) ok = mulib_typecore_text(&b, " ] >>");
    mulib_typecore_free(&previous);
    mulib_typecore_free(&key);
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
