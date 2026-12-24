#include <stddef.h>
#include <stdint.h>

typedef uintptr_t (*moonpie_stencil_raw_callback)(const uintptr_t* args, size_t arg_count);

__attribute__((used))
uintptr_t moonpie_stencil_dyncall_invoke(
    moonpie_stencil_raw_callback callback,
    const uintptr_t* args,
    size_t arg_count) {
    if (callback == NULL) {
        return 0;
    }
    return callback(args, arg_count);
}

__attribute__((used))
uintptr_t moonpie_stencil_ffi_dyncall(
    moonpie_stencil_raw_callback callback,
    const uintptr_t* args,
    size_t arg_count) {
    return moonpie_stencil_dyncall_invoke(callback, args, arg_count);
}
