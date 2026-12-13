#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFLINK
#include "mulib-pdflink.h"
#include <stdio.h>
int main(void)
{
    mulib_typecore_buf_t out = {0};
    if (!mulib_pdflink_uri(72, 700, 200, 720, "https://example.com/", &out)) return 1;
    int ok = fwrite(out.data, 1, out.size, stdout) == out.size && putchar('\n') != EOF;
    mulib_typecore_free(&out);
    return ok ? 0 : 1;
}
