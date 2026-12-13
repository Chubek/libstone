#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFDATE
#include "mulib-pdfdate.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *input = "20240229153000+05'30'";
    mulib_pdfdate_t date;
    mulib_typecore_buf_t output = {0};
    if (!mulib_pdfdate_parse(input, strlen(input), &date) ||
        !mulib_pdfdate_format(&date, &output)) {
        mulib_typecore_free(&output);
        return 1;
    }
    fwrite(output.data, 1, output.size, stdout);
    putchar('\n');
    mulib_typecore_free(&output);
    return 0;
}
