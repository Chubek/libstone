/** @file mulib-pdfform.h
 * @brief Emit simple AcroForm text widgets and an AcroForm dictionary.
 * ISO C11. Define MULIB_IMPL_PDFFORM and MULIB_IMPL_TYPECORE once.
 * See manual/mulib-pdfform.md for integration and limitations.
 */
#ifndef MULIB_PDFFORM_H
#define MULIB_PDFFORM_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif

#define MULIB_PDFFORM_READ_ONLY 1u
#define MULIB_PDFFORM_REQUIRED 2u
#define MULIB_PDFFORM_MULTILINE 4096u
#define MULIB_PDFFORM_PASSWORD 8192u

typedef struct mulib_pdfform_text {
    const char *name;             /* nonempty UTF-8 partial field name, no '.' */
    const char *value;            /* UTF-8, NULL omits /V */
    unsigned page_object;         /* generation zero */
    int left, bottom, right, top; /* page points */
    unsigned flags;               /* MULIB_PDFFORM_* */
    unsigned max_length;          /* zero omits /MaxLen */
} mulib_pdfform_text_t;

/* Append a combined text field/widget dictionary body. */
int mulib_pdfform_text_field(const mulib_pdfform_text_t *field,
                             mulib_typecore_buf_t *out);
/* Append an AcroForm dictionary for nonempty generation-zero field refs.
 * font_object refers to a suitable font object, registered as /Helv. */
int mulib_pdfform_acroform(const unsigned *field_objects, size_t count,
                           unsigned font_object, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFFORM) && !defined(MULIB_PDFFORM_IMPLEMENTED)
#define MULIB_PDFFORM_IMPLEMENTED
#include "detail/mulib-pdfemit.h"
#ifdef __cplusplus
extern "C" {
#endif
int
mulib_pdfform_text_field(const mulib_pdfform_text_t *f, mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t b = {0};
    const unsigned allowed = MULIB_PDFFORM_READ_ONLY | MULIB_PDFFORM_REQUIRED |
                             MULIB_PDFFORM_MULTILINE | MULIB_PDFFORM_PASSWORD;
    if (!f || !out || !f->name || !*f->name || strchr(f->name, '.') ||
        !f->page_object || f->left >= f->right || f->bottom >= f->top ||
        (f->flags & ~allowed)) return 0;
    int ok = mulib_typecore_text(&b, "<< /Type /Annot /Subtype /Widget /FT /Tx /T ") &&
             mulib_pdfemit_string(&b, f->name);
    if (ok && f->value)
        ok = mulib_typecore_text(&b, " /V ") && mulib_pdfemit_string(&b, f->value);
    if (ok)
        ok = mulib_pdfemit_fmt(&b, " /Rect [%d %d %d %d] /P %u 0 R /F 4 /Ff %u",
                               f->left, f->bottom, f->right, f->top,
                               f->page_object, f->flags);
    if (ok && f->max_length)
        ok = mulib_pdfemit_fmt(&b, " /MaxLen %u", f->max_length);
    if (ok) ok = mulib_typecore_text(&b, " >>");
    return mulib_pdfemit_finish(out, &b, ok);
}

int
mulib_pdfform_acroform(const unsigned *fields, size_t count,
                       unsigned font_object, mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t b = {0};
    if (!fields || !count || !font_object || !out) return 0;
    for (size_t i = 0; i < count; ++i)
        if (!fields[i]) return 0;
    int ok = mulib_typecore_text(&b, "<< /Fields [");
    for (size_t i = 0; ok && i < count; ++i)
        ok = mulib_pdfemit_fmt(&b, "%s%u 0 R", i ? " " : "", fields[i]);
    if (ok)
        ok = mulib_pdfemit_fmt(&b, "] /NeedAppearances true"
                               " /DA (/Helv 12 Tf 0 g)"
                               " /DR << /Font << /Helv %u 0 R >> >> >>",
                               font_object);
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
