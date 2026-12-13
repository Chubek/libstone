/* Standalone API contract test for mulib-pdftextlayout. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFTEXTLAYOUT
#include "mulib-pdftextlayout.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    mulib_pdftextlayout_span_t spans[] = {
        {0, 100, "Hello"},
        {9.2 * 11, 100, "World"},
        {9.2 * 2, 90, "Second"},
        {9.2 * 6, 100, "wide"},
    };
    mulib_typecore_buf_t out = {0};
    assert(mulib_pdftextlayout_monospace(spans, 4, 9.2, 0.5, 80, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((const char *)out.data, "Hello wide World\n  Second\n"));
    size_t before = out.size;
    assert(!mulib_pdftextlayout_monospace(spans, 4, 9.2, 0.5, 3, &out));
    assert(out.size == before);
    assert(!mulib_pdftextlayout_monospace(spans, 4, 0, 0.5, 80, &out));
    assert(!mulib_pdftextlayout_monospace(spans, 1, 9.2, -1, 80, &out));

    mulib_pdftextlayout_span_t bad = {0, 0, "bad\n"};
    assert(!mulib_pdftextlayout_monospace(&bad, 1, 9.2, 0.5, 80, &out));
    bad.text = "\xff";
    assert(!mulib_pdftextlayout_monospace(&bad, 1, 9.2, 0.5, 80, &out));
    assert(mulib_pdftextlayout_monospace(NULL, 0, 9.2, 0.5, 80, &out));
    assert(out.size == before);
    mulib_typecore_free(&out);
    return 0;
}
