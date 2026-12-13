#include <stdlib.h>
static int allocations_left = -1;
static void *test_realloc(void *p, size_t n)
{
    if (allocations_left == 0) return NULL;
    if (allocations_left > 0) --allocations_left;
    return realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFSTRING
#include "mulib-pdfstring.h"
#include <assert.h>

static void check(const char *s, size_t n, const void *expected, size_t count)
{
    mulib_typecore_buf_t b = {0};
    assert(mulib_pdfstring_decode(s, n, &b));
    assert(b.size == count && (!count || !memcmp(b.data, expected, count)));
    mulib_typecore_free(&b);
}
int main(void)
{
    static const char *bad[] = {"", "x", "(", ")", "<", "<<>>", "<0g>", "<0",
                                "<00>x", "(a", "(a)b", "(a\\)", "(a(b)"};
    unsigned char all[256];
    mulib_typecore_buf_t b = {0}, encoded = {0}, decoded = {0};
    size_t i;
    for (i = 0; i < sizeof all; ++i) all[i] = (unsigned char)i;
    assert(mulib_pdfstring_encode_literal(all, sizeof all, &encoded));
    assert(mulib_pdfstring_decode((char *)encoded.data, encoded.size, &decoded));
    assert(decoded.size == sizeof all && !memcmp(decoded.data, all, sizeof all));
    mulib_typecore_free(&encoded);
    mulib_typecore_free(&decoded);
    assert(mulib_pdfstring_encode_hex(all, sizeof all, &encoded));
    assert(mulib_pdfstring_decode((char *)encoded.data, encoded.size, &decoded));
    assert(decoded.size == sizeof all && !memcmp(decoded.data, all, sizeof all));
#define CHECK(s, expected, count) check(s, sizeof(s) - 1, expected, count)
    CHECK("(a(b)c)", "a(b)c", 5);
    CHECK("(\\n\\r\\t\\b\\f\\(\\)\\\\\\q)", "\n\r\t\b\f()\\q", 9);
    CHECK("(\\1\\12\\1234\\777)", "\1\12S4\xff", 5);
    CHECK("(a\r\nb\rc\nd)", "a\nb\nc\nd", 7);
    CHECK("(a\\\r\nb\\\rc\\\nd)", "abcd", 4);
    CHECK("< 4 1 4>", "A@", 2);
    CHECK("<\0\t\n\f\r >", "", 0);
    CHECK("()", "", 0);
#undef CHECK
    assert(mulib_typecore_text(&b, "prefix"));
    for (i = 0; i < sizeof bad / sizeof *bad; ++i) {
        assert(!mulib_pdfstring_decode(bad[i], strlen(bad[i]), &b));
        assert(b.size == 6 && !memcmp(b.data, "prefix", 6));
    }
    assert(!mulib_pdfstring_decode(NULL, 0, &b));
    assert(!mulib_pdfstring_encode_hex(NULL, 1, &b));
    assert(!mulib_pdfstring_encode_literal("x", 1, NULL));
    assert(mulib_pdfstring_encode_literal(b.data, b.size, &b));
    assert(b.size == 14 && !memcmp(b.data, "prefix(prefix)", 14));
    mulib_typecore_free(&b);
    for (i = 0; i < 2; ++i) {
        allocations_left = (int)i;
        assert(!mulib_pdfstring_decode("(abc)", 5, &b));
        assert(!b.data && !b.size && !b.capacity);
    }
    allocations_left = -1;
    assert(mulib_typecore_text(&b, "prefix"));
    {
        unsigned char *old = b.data;
        size_t cap = b.capacity;
        char big[102];
        memset(big, 'x', sizeof big);
        big[0] = '('; big[101] = ')';
        /* Two allocations build the temporary; the final append must fail. */
        allocations_left = 2;
        assert(!mulib_pdfstring_decode(big, sizeof big, &b));
        assert(b.data == old && b.capacity == cap && b.size == 6 &&
               !memcmp(b.data, "prefix", 6));
    }
    allocations_left = -1;
    mulib_typecore_free(&b);
    mulib_typecore_free(&encoded);
    mulib_typecore_free(&decoded);
    return 0;
}
