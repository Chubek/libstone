#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct moonpie_stencil_ffi_symbol {
    const char* name;
    void* address;
};

__attribute__((used))
const struct moonpie_stencil_ffi_symbol* moonpie_stencil_ffi_lookup(
    const struct moonpie_stencil_ffi_symbol* symbols,
    size_t symbol_count,
    const char* name) {
    size_t index = 0;
    if (symbols == NULL || name == NULL) {
        return NULL;
    }

    for (index = 0; index < symbol_count; ++index) {
        if (symbols[index].name != NULL && strcmp(symbols[index].name, name) == 0) {
            return &symbols[index];
        }
    }

    return NULL;
}

__attribute__((used))
int moonpie_stencil_ffi_has_symbol(
    const struct moonpie_stencil_ffi_symbol* symbols,
    size_t symbol_count,
    const char* name) {
    return moonpie_stencil_ffi_lookup(symbols, symbol_count, name) != NULL ? 1 : 0;
}
