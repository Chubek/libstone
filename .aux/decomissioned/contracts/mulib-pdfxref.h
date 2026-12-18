/** @file mulib-pdfxref.h
 * @brief Serialize classic PDF cross-reference table subsections.
 * Define MULIB_IMPL_PDFXREF and MULIB_IMPL_TYPECORE once.
 * See manual/mulib-pdfxref.md for contracts and limitations.
 */
#ifndef MULIB_PDFXREF_H
#define MULIB_PDFXREF_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_pdfxref_entry {
    uint64_t field; /* byte offset for in-use, next free object for free */
    unsigned generation;
    int in_use; /* exactly 0 or 1 */
} mulib_pdfxref_entry_t;
typedef struct mulib_pdfxref_section {
    uint32_t first;
    const mulib_pdfxref_entry_t *entries;
    size_t count;
} mulib_pdfxref_section_t;
int mulib_pdfxref_write(const mulib_pdfxref_section_t *sections, size_t count,
                        mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFXREF) && !defined(MULIB_PDFXREF_IMPLEMENTED)
#define MULIB_PDFXREF_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfxref_write(const mulib_pdfxref_section_t *sections, size_t count,
                        mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t tmp = {0};
    uint64_t last = 0;
    int ok = 1;
    if (!out || !sections || !count) return 0;
    for (size_t i = 0; i < count; ++i) {
        const mulib_pdfxref_section_t *s = &sections[i];
        uint64_t end;
        if (!s->entries || !s->count ||
            s->count - 1 > (size_t)(UINT32_MAX - s->first)) return 0;
        end = (uint64_t)s->first + s->count - 1;
        if (i && (uint64_t)s->first <= last) return 0;
        last = end;
        for (size_t j = 0; j < s->count; ++j) {
            const mulib_pdfxref_entry_t *e = &s->entries[j];
            if (e->field > UINT64_C(9999999999) || e->generation > 65535 ||
                (e->in_use != 0 && e->in_use != 1)) return 0;
            if (s->first == 0 && j == 0 && (e->in_use || e->generation != 65535))
                return 0;
        }
    }
    ok = mulib_typecore_text(&tmp, "xref\n");
    for (size_t i = 0; ok && i < count; ++i) {
        char line[64];
        int n = snprintf(line, sizeof line, "%lu %zu\n",
                         (unsigned long)sections[i].first, sections[i].count);
        ok = n > 0 && (size_t)n < sizeof line &&
             mulib_typecore_append(&tmp, line, (size_t)n);
        for (size_t j = 0; ok && j < sections[i].count; ++j) {
            const mulib_pdfxref_entry_t *e = &sections[i].entries[j];
            n = snprintf(line, sizeof line, "%010llu %05u %c \n",
                         (unsigned long long)e->field, e->generation,
                         e->in_use ? 'n' : 'f');
            ok = n == 20 && mulib_typecore_append(&tmp, line, 20);
        }
    }
    if (ok) ok = mulib_typecore_append(out, tmp.data, tmp.size);
    mulib_typecore_free(&tmp);
    return ok;
}
#ifdef __cplusplus
}
#endif
#endif
