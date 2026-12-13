/* Standalone API contract test for mulib-pdfsecurity. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFSECURITY
#include "mulib-pdfsecurity.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    unsigned char owner[32], user[32], id[16];
    for (unsigned i = 0; i < 32; ++i) {
        owner[i] = (unsigned char)i;
        user[i] = (unsigned char)(i + 32);
    }
    for (unsigned i = 0; i < 16; ++i) id[i] = (unsigned char)(i + 0x40);
    int32_t denied = mulib_pdfsecurity_permissions(0);
    int32_t allowed = mulib_pdfsecurity_permissions(MULIB_PDFSECURITY_ALL);
    assert(denied == -3904);
    assert(allowed == -4);
    assert(mulib_pdfsecurity_check(denied, 0));
    assert(!mulib_pdfsecurity_check(denied, MULIB_PDFSECURITY_PRINT));
    assert(mulib_pdfsecurity_check(allowed, MULIB_PDFSECURITY_ALL));
    assert(!mulib_pdfsecurity_check(allowed, 0x100u));

    mulib_typecore_buf_t out = {0};
    assert(mulib_pdfsecurity_dictionary(3, 128, denied, owner, user, &out));
    assert(mulib_typecore_ends(&out));
    assert(strstr((const char *)out.data,
                  "<< /Filter /Standard /V 2 /R 3 /Length 128 /P -3904"));
    assert(strstr((const char *)out.data, "/O <000102030405060708090A0B0C0D0E0F"));
    assert(strstr((const char *)out.data, "/U <202122232425262728292A2B2C2D2E2F"));
    size_t before = out.size;
    assert(!mulib_pdfsecurity_dictionary(2, 128, denied, owner, user, &out));
    assert(!mulib_pdfsecurity_dictionary(3, 129, denied, owner, user, &out));
    assert(!mulib_pdfsecurity_dictionary(3, 128, 0, owner, user, &out));
    assert(!mulib_pdfsecurity_dictionary(9, 128, denied, owner, user, &out));
    assert(out.size == before);
    assert(mulib_pdfsecurity_dictionary(4, 128, denied, owner, user, &out));
    assert(strstr((const char *)out.data, "/V 4 /R 4 /CF << /StdCF"));
    mulib_typecore_free(&out);
    assert(mulib_pdfsecurity_trailer_id(id, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((const char *)out.data,
                   "[<404142434445464748494A4B4C4D4E4F> "
                   "<404142434445464748494A4B4C4D4E4F>]"));
    mulib_typecore_free(&out);
    return 0;
}
