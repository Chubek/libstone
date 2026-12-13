/* Standalone API and allocation-failure tests. */
#include <stdlib.h>
static int allocations_until_failure = -1;
static void *test_realloc(void *p, size_t n)
{
    if (allocations_until_failure == 0) return NULL;
    if (allocations_until_failure > 0) --allocations_until_failure;
    return realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFFORM
#include "mulib-pdfform.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    mulib_typecore_buf_t out = {0};
    mulib_pdfform_text_t f = {"Name", "A \xF0\x9F\x98\x80", 7,
                              10, 20, 110, 40,
                              MULIB_PDFFORM_REQUIRED | MULIB_PDFFORM_MULTILINE, 30};
    assert(mulib_pdfform_text_field(&f, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((char *)out.data,
        "<< /Type /Annot /Subtype /Widget /FT /Tx /T <FEFF004E0061006D0065>"
        " /V <FEFF00410020D83DDE00> /Rect [10 20 110 40] /P 7 0 R"
        " /F 4 /Ff 4098 /MaxLen 30 >>"));
    size_t before = out.size;
    f.name = "bad.name";
    assert(!mulib_pdfform_text_field(&f, &out));
    f.name = "ok"; f.value = "\xC0\x80";
    assert(!mulib_pdfform_text_field(&f, &out));
    f.value = NULL; f.flags = 4;
    assert(!mulib_pdfform_text_field(&f, &out));
    f.flags = 0; f.right = f.left;
    assert(!mulib_pdfform_text_field(&f, &out));
    f.right = 110; f.page_object = 0;
    assert(!mulib_pdfform_text_field(&f, &out));
    assert(out.size == before);
    assert(mulib_typecore_ends(&out));
    assert(strstr((char *)out.data, "/MaxLen 30 >>"));
    mulib_typecore_free(&out);

    f.page_object = 7; f.name = "empty"; f.value = NULL;
    f.max_length = 0;
    assert(mulib_pdfform_text_field(&f, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strstr((char *)out.data, " /V ") &&
           !strstr((char *)out.data, " /MaxLen "));
    mulib_typecore_free(&out);

    unsigned fields[] = {3, 5};
    assert(mulib_pdfform_acroform(fields, 2, 8, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((char *)out.data,
        "<< /Fields [3 0 R 5 0 R] /NeedAppearances true"
        " /DA (/Helv 12 Tf 0 g) /DR << /Font << /Helv 8 0 R >> >> >>"));
    before = out.size;
    fields[1] = 0;
    assert(!mulib_pdfform_acroform(fields, 2, 8, &out));
    assert(!mulib_pdfform_acroform(fields, 0, 8, &out));
    assert(!mulib_pdfform_acroform(fields, 1, 0, &out));
    assert(out.size == before);
    mulib_typecore_free(&out);

    f.page_object = 7; f.name = "Name"; f.value = "value";
    for (int fail = 0; fail < 8; ++fail) {
        mulib_typecore_buf_t b = {0};
        assert(mulib_typecore_text(&b, "prefix"));
        allocations_until_failure = fail;
        int ok = mulib_pdfform_text_field(&f, &b);
        allocations_until_failure = -1;
        if (!ok) assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
        mulib_typecore_free(&b);
    }
    fields[1] = 5;
    for (int fail = 0; fail < 8; ++fail) {
        mulib_typecore_buf_t b = {0};
        assert(mulib_typecore_text(&b, "prefix"));
        allocations_until_failure = fail;
        int ok = mulib_pdfform_acroform(fields, 2, 8, &b);
        allocations_until_failure = -1;
        if (!ok) assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
        mulib_typecore_free(&b);
    }
    return 0;
}
