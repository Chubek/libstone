/** @file mulib-pdfdest.h
 * Explicit PDF destination arrays. Define MULIB_IMPL_PDFDEST once, together
 * with MULIB_IMPL_TYPECORE. See manual/mulib-pdfdest.md.
 */
#ifndef MULIB_PDFDEST_H
#define MULIB_PDFDEST_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum mulib_pdfdest_kind {
    MULIB_PDFDEST_XYZ, MULIB_PDFDEST_FIT, MULIB_PDFDEST_FITH,
    MULIB_PDFDEST_FITV, MULIB_PDFDEST_FITR, MULIB_PDFDEST_FITB,
    MULIB_PDFDEST_FITBH, MULIB_PDFDEST_FITBV
} mulib_pdfdest_kind_t;

typedef struct mulib_pdfdest {
    size_t page;                 /* page object number, generation zero */
    mulib_pdfdest_kind_t kind;
    int values[4];               /* coordinates; XYZ zoom in thousandths */
    unsigned present;            /* bit per value; see manual */
} mulib_pdfdest_t;

int mulib_pdfdest_emit(const mulib_pdfdest_t *dest, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PDFDEST) && !defined(MULIB_PDFDEST_IMPLEMENTED)
#define MULIB_PDFDEST_IMPLEMENTED
#include "detail/mulib-pdfemit.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_pdfdest_emit(const mulib_pdfdest_t *d, mulib_typecore_buf_t *out)
{
    static const char *const names[] = {"XYZ", "Fit", "FitH", "FitV", "FitR", "FitB", "FitBH", "FitBV"};
    unsigned count, allowed;
    if (!d || !out || !d->page || d->page > 8388607 ||
        (unsigned)d->kind > (unsigned)MULIB_PDFDEST_FITBV) return 0;
    switch (d->kind) {
    case MULIB_PDFDEST_XYZ: count = 3; break;
    case MULIB_PDFDEST_FITH: case MULIB_PDFDEST_FITV:
    case MULIB_PDFDEST_FITBH: case MULIB_PDFDEST_FITBV: count = 1; break;
    case MULIB_PDFDEST_FITR: count = 4; break;
    default: count = 0; break;
    }
    allowed = (1u << count) - 1u;
    if ((d->present & ~allowed) ||
        (d->kind == MULIB_PDFDEST_FITR &&
         (d->present != 15u || d->values[0] >= d->values[2] || d->values[1] >= d->values[3])) ||
        (d->kind == MULIB_PDFDEST_XYZ && (d->present & 4u) && d->values[2] < 0)) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdfemit_fmt(&b, "[%zu 0 R /%s", d->page, names[d->kind]);
    for (unsigned i = 0; ok && i < count; ++i) {
        if (!(d->present & (1u << i))) ok = mulib_typecore_text(&b, " null");
        else if (d->kind == MULIB_PDFDEST_XYZ && i == 2)
            ok = mulib_pdfemit_fmt(&b, " %d.%03d", d->values[i] / 1000, d->values[i] % 1000);
        else ok = mulib_pdfemit_fmt(&b, " %d", d->values[i]);
    }
    if (ok) ok = mulib_typecore_byte(&b, ']');
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
