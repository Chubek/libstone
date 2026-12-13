#include <stdlib.h>
#include <string.h>
#include <assert.h>
static int remaining = -1;
static void *test_realloc(void *p, size_t n) {
    if (remaining == 0) return NULL;
    if (remaining > 0) --remaining;
    return realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFDEST
#include "mulib-pdfdest.h"
static void check(mulib_pdfdest_t d, const char *expected) {
    mulib_typecore_buf_t b = {0};
    assert(mulib_pdfdest_emit(&d, &b));
    assert(b.size == strlen(expected) && !memcmp(b.data, expected, b.size));
    mulib_typecore_free(&b);
}
int main(void) {
    mulib_pdfdest_t d = {42, MULIB_PDFDEST_XYZ, { -12, 100, 1250, 0 }, 7};
    check(d, "[42 0 R /XYZ -12 100 1.250]");
    d.present = 0; check(d, "[42 0 R /XYZ null null null]");
    d.present = 4; d.values[2] = 0; check(d, "[42 0 R /XYZ null null 0.000]");
    d.kind = MULIB_PDFDEST_FIT; d.present = 0; check(d, "[42 0 R /Fit]");
    d.kind = MULIB_PDFDEST_FITB; check(d, "[42 0 R /FitB]");
    d.kind = MULIB_PDFDEST_FITH; d.present = 1; d.values[0] = -123; check(d, "[42 0 R /FitH -123]");
    d.kind = MULIB_PDFDEST_FITV; d.present = 0; check(d, "[42 0 R /FitV null]");
    d.kind = MULIB_PDFDEST_FITBH; d.present = 1; d.values[0] = 23; check(d, "[42 0 R /FitBH 23]");
    d.kind = MULIB_PDFDEST_FITBV; check(d, "[42 0 R /FitBV 23]");
    d.kind = MULIB_PDFDEST_FITR; d.present = 15; d.values[0] = -1; d.values[1] = -2; d.values[2] = 3; d.values[3] = 4;
    check(d, "[42 0 R /FitR -1 -2 3 4]");
    mulib_typecore_buf_t b = {0}; assert(mulib_typecore_text(&b, "prefix"));
    assert(!mulib_pdfdest_emit(NULL, &b)); assert(!mulib_pdfdest_emit(&d, NULL));
    d.values[2] = -1; assert(!mulib_pdfdest_emit(&d, &b)); d.values[2] = 3;
    d.present = 7; assert(!mulib_pdfdest_emit(&d, &b));
    d.kind = MULIB_PDFDEST_XYZ; d.present = 4; d.values[2] = -1; assert(!mulib_pdfdest_emit(&d, &b));
    d.values[2] = 1; d.present = 8; assert(!mulib_pdfdest_emit(&d, &b));
    d.present = 0; d.page = 0; assert(!mulib_pdfdest_emit(&d, &b));
    d.page = 8388608; assert(!mulib_pdfdest_emit(&d, &b));
    d.page = 1; d.kind = (mulib_pdfdest_kind_t)-1; assert(!mulib_pdfdest_emit(&d, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    d.kind = MULIB_PDFDEST_FIT; remaining = 0; assert(!mulib_pdfdest_emit(&d, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    remaining = 1; b.capacity = b.size; assert(!mulib_pdfdest_emit(&d, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    remaining = -1; assert(mulib_pdfdest_emit(&d, &b));
    assert(b.size == strlen("prefix[1 0 R /Fit]") &&
           !memcmp(b.data, "prefix[1 0 R /Fit]", b.size));
    mulib_typecore_free(&b);
    return 0;
}
