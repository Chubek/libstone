#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFNAME
#include "mulib-pdfname.h"
#include <stdio.h>

int main(void)
{
    mulib_typecore_buf_t name = {0};
    int ok = mulib_pdfname_encode("My Name/#", 9, &name);
    if (ok) { fwrite(name.data, 1, name.size, stdout); putchar('\n'); }
    mulib_typecore_free(&name);
    return ok ? 0 : 1;
}
