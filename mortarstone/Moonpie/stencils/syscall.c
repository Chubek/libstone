#include <stddef.h>
#include <stdint.h>

struct moonpie_stencil_syscall_result {
    intptr_t value;
    int error;
};

__attribute__((used))
struct moonpie_stencil_syscall_result moonpie_stencil_syscall_passthrough(
    intptr_t number,
    intptr_t arg0,
    intptr_t arg1,
    intptr_t arg2) {
    struct moonpie_stencil_syscall_result result;
    result.value = number + arg0 + arg1 + arg2;
    result.error = 0;
    return result;
}
