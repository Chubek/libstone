#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFXREF
#include "mulib-pdfxref.h"
int main(void)
{
    const mulib_pdfxref_entry_t entries[] = {{0, 65535, 0}, {17, 0, 1}};
    const mulib_pdfxref_section_t section = {0, entries, 2};
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdfxref_write(&section, 1, &b);
    if (ok) fwrite(b.data, 1, b.size, stdout);
    mulib_typecore_free(&b);
    return ok ? 0 : 1;
}
