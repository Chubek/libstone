/* Standalone API contract test for mulib-pdfpage. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFPAGE
#include "mulib-pdfpage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    size_t pages[16] = {0}, count = 0;
    mulib_pdfpage_range_t ranges[8] = {{0}};
    size_t starts[4] = {0}, total = 0;
    char label[32];

    assert(mulib_pdfpage_parse("1-3,5,8-", 10, pages, 16, &count));
    assert(count == 7 && pages[0] == 0 && pages[2] == 2 && pages[3] == 4
           && pages[6] == 9);
    assert(mulib_pdfpage_parse("-3", 5, pages, 16, &count));
    assert(count == 3 && pages[0] == 0 && pages[2] == 2);
    assert(mulib_pdfpage_parse("2,2,1", 5, pages, 16, &count));
    assert(count == 3 && pages[0] == 1 && pages[1] == 1 && pages[2] == 0);
    pages[0] = 77;
    assert(!mulib_pdfpage_parse("1-10", 10, pages, 4, &count));
    assert(pages[0] == 77);
    assert(!mulib_pdfpage_parse("0", 10, pages, 16, &count));
    assert(!mulib_pdfpage_parse("0-3", 10, pages, 16, &count));
    assert(!mulib_pdfpage_parse("4-2", 10, pages, 16, &count));
    assert(!mulib_pdfpage_parse("11", 10, pages, 16, &count));
    assert(!mulib_pdfpage_parse("1,,2", 10, pages, 16, &count));
    assert(!mulib_pdfpage_parse("a", 10, pages, 16, &count));
    assert(!mulib_pdfpage_parse("", 10, pages, 16, &count));

    assert(mulib_pdfpage_split(10, 3, ranges, 8, &count));
    assert(count == 4 && ranges[0].first == 0 && ranges[0].count == 3
           && ranges[1].first == 3 && ranges[3].first == 9
           && ranges[3].count == 1);
    assert(!mulib_pdfpage_split(10, 3, ranges, 3, &count));
    assert(!mulib_pdfpage_split(0, 3, ranges, 8, &count));
    assert(!mulib_pdfpage_split(10, 0, ranges, 8, &count));

    size_t counts[3] = {2, 3, 1};
    assert(mulib_pdfpage_merge(counts, 3, starts, &total));
    assert(total == 6 && starts[0] == 0 && starts[1] == 2 && starts[2] == 5);
    counts[1] = 0;
    assert(!mulib_pdfpage_merge(counts, 3, starts, &total));

    mulib_pdfpage_range_t first = {0, 3};
    mulib_pdfpage_range_t one = {4, 1};
    assert(mulib_pdfpage_range_label(&first, label, sizeof label)
           && !strcmp(label, "1-3"));
    assert(mulib_pdfpage_range_label(&one, label, sizeof label)
           && !strcmp(label, "5-5"));
    assert(!mulib_pdfpage_range_label(&one, label, 3));
    assert(!mulib_pdfpage_range_label(NULL, label, sizeof label));
    return 0;
}
