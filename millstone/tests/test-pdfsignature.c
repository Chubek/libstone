/* Standalone API contract test for mulib-pdfsignature. */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFSIGNATURE
#include "mulib-pdfsignature.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    mulib_typecore_buf_t out = {0};
    assert(mulib_pdfsignature_field("Sig (1)", 7, 10, 20, 110, 80, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((const char *)out.data,
                   "<< /Type /Annot /Subtype /Widget /FT /Sig /T (Sig \\(1\\))"
                   " /Rect [10 20 110 80] /P 7 0 R /F 4 /MK << /BC [0 0 0] >> >>"));
    size_t before = out.size;
    assert(!mulib_pdfsignature_field("", 7, 10, 20, 110, 80, &out));
    assert(!mulib_pdfsignature_field("Sig", 0, 10, 20, 110, 80, &out));
    assert(!mulib_pdfsignature_field("Sig", 7, 10, 20, 10, 80, &out));
    assert(out.size == before);
    mulib_typecore_free(&out);

    size_t range[4] = {0, 100, 200, 300};
    assert(mulib_pdfsignature_dictionary("adbe.pkcs7.detached", "00FF",
                                         range, &out));
    assert(mulib_typecore_ends(&out));
    assert(!strcmp((const char *)out.data,
                   "<< /Type /Sig /Filter /Adobe.PPKLite"
                   " /SubFilter /adbe.pkcs7.detached"
                   " /ByteRange [0 100 200 300] /Contents <00FF> >>"));
    before = out.size;
    assert(!mulib_pdfsignature_dictionary("bad name", "00FF", range, &out));
    assert(!mulib_pdfsignature_dictionary("adbe.pkcs7.detached", "0", range,
                                          &out));
    assert(!mulib_pdfsignature_dictionary("adbe.pkcs7.detached", "0G", range,
                                          &out));
    assert(out.size == before);
    mulib_typecore_free(&out);

    size_t filled[4] = {0};
    assert(mulib_pdfsignature_byte_range(1000, 100, 50, filled));
    assert(filled[0] == 0 && filled[1] == 100 && filled[2] == 150
           && filled[3] == 850);
    assert(!mulib_pdfsignature_byte_range(1000, 990, 20, filled));
    assert(!mulib_pdfsignature_byte_range(1000, 1000, 0, filled));
    return 0;
}
