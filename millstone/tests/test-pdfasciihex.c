#include <stdlib.h>
static int allocations, fail_at;
static void *test_realloc(void *p, size_t n) {
    if (++allocations == fail_at) return NULL;
    return realloc(p, n);
}
#define MULIB_TYPECORE_REALLOC test_realloc
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFASCIIHEX
#include "mulib-pdfasciihex.h"
#include <assert.h>

int main(void)
{
    unsigned char bytes[256];
    mulib_typecore_buf_t enc = {0}, dec = {0}, out = {0};
    for (unsigned i = 0; i < 256; ++i) bytes[i] = (unsigned char)i;
    assert(mulib_pdfasciihex_encode(bytes, sizeof bytes, &enc));
    assert(enc.size == 513 && enc.data[512] == '>');
    assert(!memcmp(enc.data, "00010203", 8));
    assert(mulib_pdfasciihex_decode(enc.data, enc.size, &dec));
    assert(dec.size == sizeof bytes && !memcmp(dec.data, bytes, sizeof bytes));
    mulib_typecore_free(&dec);
    {
        static const unsigned char mixed[] = {0, 9, 10, 12, 13, 32, 'a', 'B', 'c', '>', 0, ' '};
        assert(mulib_pdfasciihex_decode(mixed, sizeof mixed, &dec));
        assert(dec.size == 2 && dec.data[0] == 0xab && dec.data[1] == 0xc0);
    }
    assert(mulib_typecore_text(&out, "prefix"));
    {
        const char *bad[] = {"", "0", "00", "0g>", "<00>", "00>x", ">>", "0\v>"};
        for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
            assert(!mulib_pdfasciihex_decode(bad[i], strlen(bad[i]), &out));
            assert(out.size == 6 && !memcmp(out.data, "prefix", 6));
        }
    }
    assert(!mulib_pdfasciihex_encode(NULL, 1, &out));
    assert(!mulib_pdfasciihex_decode(NULL, 1, &out));
    assert(!mulib_pdfasciihex_encode(bytes, SIZE_MAX, &out));
    assert(!mulib_pdfasciihex_decode(">", 1, NULL));
    assert(mulib_pdfasciihex_encode(NULL, 0, &out));
    assert(out.size == 7 && out.data[6] == '>');
    assert(mulib_pdfasciihex_decode(">", 1, &out) && out.size == 7);
    mulib_typecore_free(&out);
    assert(mulib_typecore_text(&out, "ABC>"));
    assert(mulib_pdfasciihex_decode(out.data, out.size, &out));
    assert(out.size == 6 && out.data[4] == 0xab && out.data[5] == 0xc0);
    assert(mulib_pdfasciihex_encode(out.data + 4, 2, &out));
    assert(out.size == 11 && !memcmp(out.data + 6, "ABC0>", 5));
    mulib_typecore_free(&out);
    for (int failure = 1; failure <= 2; ++failure) {
        allocations = 0; fail_at = failure;
        assert(!mulib_pdfasciihex_encode(bytes, sizeof bytes, &out));
        assert(!out.data && !out.size && !out.capacity);
        allocations = 0;
        assert(!mulib_pdfasciihex_decode("AB>", 3, &out));
        assert(!out.data && !out.size && !out.capacity);
        fail_at = 0;
    }
    assert(mulib_typecore_text(&out, "prefix"));
    for (int failure = 1; failure <= 2; ++failure) {
        unsigned char *original = out.data;
        size_t capacity = out.capacity;
        allocations = 0; fail_at = failure;
        assert(!mulib_pdfasciihex_encode(bytes, sizeof bytes, &out));
        assert(out.data == original && out.capacity == capacity &&
               out.size == 6 && !memcmp(out.data, "prefix", 6));
        fail_at = 0;
    }
    mulib_typecore_free(&out);
    mulib_typecore_free(&enc);
    mulib_typecore_free(&dec);
    return 0;
}
