/* Internal PDF object emission. Build into a temporary buffer and publish once. */
#ifndef MULIB_PDFEMIT_H
#define MULIB_PDFEMIT_H
#include "../mulib-typecore.h"
#include <stdarg.h>

static inline int
mulib_pdfemit_fmt(mulib_typecore_buf_t *b, const char *fmt, ...)
{
    char text[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    return n >= 0 && (size_t)n < sizeof text &&
           mulib_typecore_append(b, text, (size_t)n);
}

/* PDF 1.4 text strings encoded as UTF-16BE with BOM in hex notation. */
static inline int
mulib_pdfemit_string(mulib_typecore_buf_t *b, const char *text)
{
    if (!text || !mulib_typecore_text(b, "<FEFF")) return 0;
    size_t i = 0, n = strlen(text);
    while (i < n) {
        uint32_t cp;
        if (!mulib_typecore_utf8((const unsigned char *)text, n, &i, &cp)) return 0;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            if (!mulib_pdfemit_fmt(b, "%04X", 0xD800u + (unsigned)(cp >> 10))) return 0;
            cp = 0xDC00u + (cp & 1023);
        }
        if (!mulib_pdfemit_fmt(b, "%04X", (unsigned)cp)) return 0;
    }
    return mulib_typecore_byte(b, '>');
}

static inline int
mulib_pdfemit_finish(mulib_typecore_buf_t *out, mulib_typecore_buf_t *tmp, int ok)
{
    int result = ok && out && mulib_typecore_append(out, tmp->data, tmp->size);
    mulib_typecore_free(tmp);
    return result;
}
#endif
