#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFSTRING
#include "mulib-pdfstring.h"
#include <stdio.h>

int main(void)
{
    mulib_typecore_buf_t text = {0};
    int ok = mulib_pdfstring_encode_literal("Hello (PDF)!\n", 13, &text);
    if (ok) { fwrite(text.data, 1, text.size, stdout); putchar('\n'); }
    mulib_typecore_free(&text);
    return ok ? 0 : 1;
}
