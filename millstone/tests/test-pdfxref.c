#include <stdlib.h>
static int allocations, fail_at;
static void *test_realloc(void *p, size_t n) {
    if (++allocations == fail_at) return NULL;
    return realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFXREF
#include "mulib-pdfxref.h"
#include <assert.h>

int main(void)
{
    mulib_pdfxref_entry_t a[] = {{2, 65535, 0}, {123, 0, 1}, {0, 1, 0}};
    mulib_pdfxref_entry_t b[] = {{UINT64_C(9999999999), 65535, 1}};
    mulib_pdfxref_section_t sections[] = {{0, a, 3}, {10, b, 1}};
    const char expected[] = "prefixxref\n0 3\n0000000002 65535 f \n"
        "0000000123 00000 n \n0000000000 00001 f \n"
        "10 1\n9999999999 65535 n \n";
    mulib_typecore_buf_t out = {0};
    assert(mulib_typecore_text(&out, "prefix"));
    assert(mulib_pdfxref_write(sections, 2, &out));
    assert(out.size == sizeof expected - 1 && !memcmp(out.data, expected, out.size));
    mulib_typecore_free(&out);
    assert(mulib_typecore_text(&out, "unchanged"));
    assert(!mulib_pdfxref_write(NULL, 1, &out));
    assert(!mulib_pdfxref_write(sections, 0, &out));
    assert(!mulib_pdfxref_write(sections, 1, NULL));
    sections[1].first = 2;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    sections[1].first = 10;
    b[0].field = UINT64_C(10000000000);
    assert(!mulib_pdfxref_write(sections, 2, &out));
    b[0].field = 0; b[0].generation = 65536;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    b[0].generation = 0; b[0].in_use = 2;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    b[0].in_use = 1; a[0].in_use = 1;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    a[0].in_use = 0; a[0].generation = 0;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    a[0].generation = 65535;
    sections[1].entries = NULL;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    sections[1].entries = b; sections[1].count = 0;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    sections[1].first = UINT32_MAX; sections[1].count = 2;
    assert(!mulib_pdfxref_write(sections, 2, &out));
    assert(out.size == 9 && !memcmp(out.data, "unchanged", 9));
    sections[1].count = 1;
    assert(mulib_pdfxref_write(sections + 1, 1, &out));
    mulib_typecore_free(&out);
    sections[1].first = 10;
    for (int failure = 1; failure <= 3; ++failure) {
        allocations = 0; fail_at = failure;
        assert(!mulib_pdfxref_write(sections, 2, &out));
        assert(!out.data && !out.size && !out.capacity);
        fail_at = 0;
    }
    assert(mulib_typecore_text(&out, "unchanged"));
    for (int failure = 1; failure <= 3; ++failure) {
        unsigned char *original = out.data;
        size_t capacity = out.capacity;
        allocations = 0; fail_at = failure;
        assert(!mulib_pdfxref_write(sections, 2, &out));
        assert(out.data == original && out.capacity == capacity &&
               out.size == 9 && !memcmp(out.data, "unchanged", 9));
        fail_at = 0;
    }
    mulib_typecore_free(&out);
    return 0;
}
