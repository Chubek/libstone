/** @file mulib-pdflink.h
 * PDF Link annotation bodies. Define MULIB_IMPL_PDFLINK once, together
 * with MULIB_IMPL_TYPECORE. See manual/mulib-pdflink.md.
 */
#ifndef MULIB_PDFLINK_H
#define MULIB_PDFLINK_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdflink_uri(int left, int bottom, int right, int top,
                      const char *uri, mulib_typecore_buf_t *out);
int mulib_pdflink_named(int left, int bottom, int right, int top,
                        const char *name, mulib_typecore_buf_t *out);
int mulib_pdflink_page(int left, int bottom, int right, int top,
                       size_t page, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PDFLINK) && !defined(MULIB_PDFLINK_IMPLEMENTED)
#define MULIB_PDFLINK_IMPLEMENTED
#include "detail/mulib-pdfemit.h"
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_pdflink_begin_(mulib_typecore_buf_t *b, int l, int bot, int r, int t)
{
    return mulib_pdfemit_fmt(b, "<< /Type /Annot /Subtype /Link /Rect [%d %d %d %d] /Border [0 0 0]", l, bot, r, t);
}
int mulib_pdflink_uri(int l, int bot, int r, int t, const char *uri, mulib_typecore_buf_t *out)
{
    static const char hex[] = "0123456789ABCDEF";
    if (!out || !uri || !*uri || l >= r || bot >= t) return 0;
    for (const unsigned char *p = (const unsigned char *)uri; *p; ++p)
        if (*p < 33 || *p > 126) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdflink_begin_(&b, l, bot, r, t) && mulib_typecore_text(&b, " /A << /S /URI /URI <");
    for (const unsigned char *p = (const unsigned char *)uri; ok && *p; ++p) {
        char pair[2] = {hex[*p >> 4], hex[*p & 15]};
        ok = mulib_typecore_append(&b, pair, 2);
    }
    if (ok) ok = mulib_typecore_text(&b, "> >> >>");
    return mulib_pdfemit_finish(out, &b, ok);
}
int mulib_pdflink_named(int l, int bot, int r, int t, const char *name, mulib_typecore_buf_t *out)
{
    if (!out || !name || !*name || l >= r || bot >= t) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdflink_begin_(&b, l, bot, r, t) && mulib_typecore_text(&b, " /Dest ") &&
             mulib_pdfemit_string(&b, name) && mulib_typecore_text(&b, " >>");
    return mulib_pdfemit_finish(out, &b, ok);
}
int mulib_pdflink_page(int l, int bot, int r, int t, size_t page, mulib_typecore_buf_t *out)
{
    if (!out || l >= r || bot >= t || !page || page > 8388607) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdflink_begin_(&b, l, bot, r, t) &&
             mulib_pdfemit_fmt(&b, " /Dest [%zu 0 R /Fit] >>", page);
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
