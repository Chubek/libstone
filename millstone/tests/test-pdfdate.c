#include <stdlib.h>
static int fail_alloc;
static void *test_realloc(void *p, size_t n) { return fail_alloc ? NULL : realloc(p, n); }
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFDATE
#include "mulib-pdfdate.h"
#include <assert.h>

static void roundtrip(const char *input, const char *expected)
{
    mulib_pdfdate_t d, again;
    mulib_typecore_buf_t b = {0};
    assert(mulib_pdfdate_parse(input, strlen(input), &d));
    assert(mulib_pdfdate_format(&d, &b));
    assert(b.size == strlen(expected) && !memcmp(b.data, expected, b.size));
    assert(mulib_pdfdate_parse((const char *)b.data, b.size, &again));
    assert(d.year == again.year && d.month == again.month && d.day == again.day);
    assert(d.hour == again.hour && d.minute == again.minute && d.second == again.second);
    assert(d.precision == again.precision && d.zone == again.zone);
    assert(d.zone_hour == again.zone_hour && d.zone_minute == again.zone_minute);
    mulib_typecore_free(&b);
}

int main(void)
{
    static const char *bad[] = {
        "", "D:", "0000", "202", "20241", "202413", "202400",
        "20240230", "19000229", "20240431", "2024010124",
        "202401012360", "20240101235960", "2024z", "2024Zx",
        "2024+", "2024+24", "2024+01'60'", "2024+01'", "2024+0100",
        "2024+01'00''", "D:2024 ", "2024010100000000"
    };
    size_t i;
    mulib_pdfdate_t d, before;
    mulib_typecore_buf_t b = {0};
    roundtrip("2024", "D:2024");
    roundtrip("D:202402", "D:202402");
    roundtrip("20240229", "D:20240229");
    roundtrip("2000022912", "D:2000022912");
    roundtrip("202401011234", "D:202401011234");
    roundtrip("D:20240101123456Z", "D:20240101123456Z");
    roundtrip("2024+05", "D:2024+05'00'");
    roundtrip("20240101123456-03'30", "D:20240101123456-03'30'");
    roundtrip("99991231235959+23'59'", "D:99991231235959+23'59'");
    memset(&d, 0x5a, sizeof d);
    before = d;
    for (i = 0; i < sizeof bad / sizeof *bad; ++i) {
        assert(!mulib_pdfdate_parse(bad[i], strlen(bad[i]), &d));
        assert(!memcmp(&d, &before, sizeof d));
    }
    assert(!mulib_pdfdate_parse("2024\0Z", 6, &d));
    assert(!mulib_pdfdate_parse(NULL, 0, &d));
    assert(!mulib_pdfdate_parse("2024", 4, NULL));
    assert(mulib_pdfdate_parse("2024", 4, &d));
    assert(mulib_typecore_text(&b, "prefix"));
    d.day = 2;
    assert(!mulib_pdfdate_format(&d, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    d.day = 1;
    d.zone = MULIB_PDFDATE_ZONE_UTC;
    d.zone_hour = 1;
    assert(!mulib_pdfdate_format(&d, &b));
    assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    d.zone_hour = 0;
    assert(!mulib_pdfdate_format(&d, NULL));
    mulib_typecore_free(&b);
    fail_alloc = 1;
    assert(!mulib_pdfdate_format(&d, &b));
    assert(!b.data && !b.size && !b.capacity);
    fail_alloc = 0;
    return 0;
}
