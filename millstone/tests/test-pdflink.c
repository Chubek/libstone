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
#define MULIB_IMPL_PDFLINK
#include "mulib-pdflink.h"
static void equal(mulib_typecore_buf_t *b, const char *s) {
    assert(b->size == strlen(s) && !memcmp(b->data, s, b->size));
    mulib_typecore_free(b);
}
int main(void) {
    mulib_typecore_buf_t b = {0};
    assert(mulib_pdflink_uri(1, 2, 3, 4, "https://x/(a)\\", &b));
    equal(&b, "<< /Type /Annot /Subtype /Link /Rect [1 2 3 4] /Border [0 0 0] /A << /S /URI /URI <68747470733A2F2F782F2861295C> >> >>");
    assert(mulib_pdflink_named(-1, -2, 3, 4, "A\xF0\x9F\x98\x80", &b));
    equal(&b, "<< /Type /Annot /Subtype /Link /Rect [-1 -2 3 4] /Border [0 0 0] /Dest <FEFF0041D83DDE00> >>");
    assert(mulib_pdflink_page(1, 2, 3, 4, 8388607, &b));
    equal(&b, "<< /Type /Annot /Subtype /Link /Rect [1 2 3 4] /Border [0 0 0] /Dest [8388607 0 R /Fit] >>");
    assert(mulib_typecore_text(&b, "prefix"));
    assert(!mulib_pdflink_uri(1, 2, 3, 4, NULL, &b));
    assert(!mulib_pdflink_uri(1, 2, 3, 4, "", &b));
    assert(!mulib_pdflink_uri(1, 2, 3, 4, "a b", &b));
    assert(!mulib_pdflink_uri(1, 2, 3, 4, "\xc3\xa9", &b));
    assert(!mulib_pdflink_named(1, 2, 3, 4, "\xc0\x80", &b));
    assert(!mulib_pdflink_named(1, 2, 3, 4, "", &b));
    assert(!mulib_pdflink_page(1, 2, 1, 4, 1, &b));
    assert(!mulib_pdflink_page(1, 4, 3, 4, 1, &b));
    assert(!mulib_pdflink_page(1, 2, 3, 4, 0, &b));
    assert(!mulib_pdflink_page(1, 2, 3, 4, 8388608, &b));
    assert(!mulib_pdflink_page(1, 2, 3, 4, 1, NULL));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    remaining = 0; assert(!mulib_pdflink_page(1, 2, 3, 4, 1, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    /* The annotation needs two allocations in its temporary buffer. */
    remaining = 2; b.capacity = b.size;
    assert(!mulib_pdflink_page(1, 2, 3, 4, 1, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    remaining = -1; assert(mulib_pdflink_page(1, 2, 3, 4, 1, &b));
    assert(b.size > 6 && !memcmp(b.data, "prefix<<", 8));
    mulib_typecore_free(&b);
    /* Each allocation point in a long URI must preserve the output. */
    for (int fail = 0; fail < 8; ++fail) {
        remaining = -1; assert(mulib_typecore_text(&b, "prefix"));
        b.capacity = b.size;
        remaining = fail;
        int ok = mulib_pdflink_uri(1, 2, 3, 4,
            "https://example.com/abcdefghijklmnopqrstuvwxyz"
            "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz", &b);
        assert(b.size >= 6 && !memcmp(b.data, "prefix", 6));
        if (!ok) assert(b.size == 6);
        remaining = -1; mulib_typecore_free(&b);
    }
    return 0;
}
