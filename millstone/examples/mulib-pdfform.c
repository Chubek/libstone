/* Build from millstone: cc -std=c11 -Ikernels examples/mulib-pdfform.c -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFFORM
#include "mulib-pdfform.h"
#include <stdio.h>

int main(void)
{
    mulib_typecore_buf_t b = {0};
    mulib_pdfform_text_t field = {"Name", "Ada", 3, 40, 700, 240, 725, 0, 40};
    unsigned fields[] = {5};
    if (!mulib_pdfform_text_field(&field, &b)) return 1;
    fwrite(b.data, 1, b.size, stdout);
    putchar('\n');
    mulib_typecore_free(&b);
    if (!mulib_pdfform_acroform(fields, 1, 6, &b)) return 1;
    fwrite(b.data, 1, b.size, stdout);
    putchar('\n');
    mulib_typecore_free(&b);
    return 0;
}
