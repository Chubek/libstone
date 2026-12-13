/* Build from millstone: cc -std=c11 -Ikernels examples/mulib-pdfattach.c -o demo */
#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFATTACH
#include "mulib-pdfattach.h"
#include <stdio.h>

int main(void)
{
    const char payload[] = "Hello, attachment!\n";
    mulib_pdfattach_entry_t entry = {"hello.txt", 2};
    mulib_typecore_buf_t stream = {0}, spec = {0}, names = {0};
    int ok = mulib_pdfattach_stream(payload, sizeof payload - 1, "text/plain", &stream) &&
             mulib_pdfattach_filespec(entry.name, "Example attachment", 1, &spec) &&
             mulib_pdfattach_names(&entry, 1, &names);
    if (ok) {
        printf("Stream object body:\n");
        fwrite(stream.data, 1, stream.size, stdout);
        printf("\nFile specification object body:\n");
        fwrite(spec.data, 1, spec.size, stdout);
        printf("\nName-tree leaf object body:\n");
        fwrite(names.data, 1, names.size, stdout);
        putchar('\n');
    }
    mulib_typecore_free(&stream);
    mulib_typecore_free(&spec);
    mulib_typecore_free(&names);
    return ok ? 0 : 1;
}
