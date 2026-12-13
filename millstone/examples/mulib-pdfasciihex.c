#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFASCIIHEX
#include "mulib-pdfasciihex.h"
int main(void)
{
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdfasciihex_encode("Hello", 5, &b);
    if (ok) { fwrite(b.data, 1, b.size, stdout); putchar('\n'); }
    mulib_typecore_free(&b);
    return ok ? 0 : 1;
}
