#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFDEST
#include "mulib-pdfdest.h"
#include <stdio.h>
int main(void)
{
    mulib_typecore_buf_t out = {0};
    mulib_pdfdest_t dest = {12, MULIB_PDFDEST_XYZ, {72, 720, 1250, 0}, 7};
    if (!mulib_pdfdest_emit(&dest, &out)) return 1;
    int ok = fwrite(out.data, 1, out.size, stdout) == out.size && putchar('\n') != EOF;
    mulib_typecore_free(&out);
    return ok ? 0 : 1;
}
