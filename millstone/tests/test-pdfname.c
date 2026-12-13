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
#define MULIB_IMPL_PDFNAME
#include "mulib-pdfname.h"
#include <assert.h>

int main(void)
{
    static const char *bad[] = {"", "name", "/a b", "/a/b", "/a%", "/#",
                                "/#0", "/#GG", "/#00", "/abc\n", "//"};
    unsigned char all[255];
    mulib_typecore_buf_t encoded = {0}, decoded = {0}, b = {0};
    size_t i;
    for (i = 0; i < sizeof all; ++i) all[i] = (unsigned char)(i + 1);
    assert(mulib_pdfname_encode(all, sizeof all, &encoded));
    assert(mulib_pdfname_decode((char *)encoded.data, encoded.size, &decoded));
    assert(decoded.size == sizeof all && !memcmp(decoded.data, all, sizeof all));
    assert(mulib_pdfname_encode("A #/\xff", 5, &b));
    assert(b.size == strlen("/A#20#23#2F#FF") && !memcmp(b.data, "/A#20#23#2F#FF", b.size));
    mulib_typecore_free(&b);
    assert(mulib_pdfname_decode("/#2f#23", 7, &b));
    assert(b.size == 2 && !memcmp(b.data, "/#", 2));
    mulib_typecore_free(&b);
    assert(mulib_pdfname_encode(NULL, 0, &b));
    assert(b.size == 1 && b.data[0] == '/');
    assert(mulib_pdfname_decode("/", 1, &b) && b.size == 1);
    for (i = 0; i < sizeof bad / sizeof *bad; ++i) {
        assert(!mulib_pdfname_decode(bad[i], strlen(bad[i]), &b));
        assert(b.size == 1 && b.data[0] == '/');
    }
    assert(!mulib_pdfname_encode("\0", 1, &b));
    assert(!mulib_pdfname_encode(NULL, 1, &b));
    assert(!mulib_pdfname_decode(NULL, 0, &b));
    assert(!mulib_pdfname_encode("a", 1, NULL));
    assert(b.size == 1 && b.data[0] == '/');
    /* Input alias survives both temporary construction and destination growth. */
    assert(mulib_pdfname_encode(b.data, b.size, &b));
    assert(b.size == 5 && !memcmp(b.data, "//#2F", 5));
    mulib_typecore_free(&b);
    for (i = 0; i < 2; ++i) {
        allocations_left = (int)i;
        assert(!mulib_pdfname_encode("abc", 3, &b));
        assert(!b.data && !b.size && !b.capacity);
    }
    allocations_left = -1;
    assert(mulib_typecore_text(&b, "prefix"));
    {
        unsigned char *old = b.data;
        size_t cap = b.capacity;
        unsigned char big[100];
        memset(big, 'x', sizeof big);
        allocations_left = 2;
        assert(!mulib_pdfname_encode(big, sizeof big, &b));
        assert(b.data == old && b.capacity == cap && b.size == 6 &&
               !memcmp(b.data, "prefix", 6));
    }
    allocations_left = -1;
    mulib_typecore_free(&b);
    mulib_typecore_free(&encoded);
    mulib_typecore_free(&decoded);
    return 0;
}
