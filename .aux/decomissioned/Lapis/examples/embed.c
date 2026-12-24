#define LAPIS_IMPLEMENTATION
#include "lapis.h"

static lapis_status square(lapis_vm *vm, lapis_value self, size_t argc,
                           const lapis_value *args, lapis_value *out, void *ctx)
{
    (void)vm; (void)self; (void)argc; (void)ctx;
    if (args[0].type != LAPIS_INTEGER) return LAPIS_TYPE_ERROR;
    int64_t n = args[0].as.integer;
    if (n < -3037000499LL || n > 3037000499LL) return LAPIS_RANGE_ERROR;
    *out = lapis_integer(n * n);
    return LAPIS_OK;
}

int main(void)
{
    lapis_vm *vm = lapis_vm_new(NULL);
    if (!vm) return 1;
    lapis_value value;
    lapis_error error;
    const char source[] = "[1, 2, 3].map { |x| host_square(x) }";
    lapis_status status = lapis_vm_bind(vm, "host_square", 1, 1, square, NULL);
    if (status == LAPIS_OK)
        status = lapis_eval(vm, source, sizeof source - 1, &value, &error);
    if (status == LAPIS_OK) {
        status = lapis_inspect(vm, value);
        putchar('\n');
    }
    lapis_vm_free(vm);
    return status == LAPIS_OK ? 0 : 1;
}
