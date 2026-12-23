#include "som_sdk.h"
#include <stdio.h>

static som_value twice(som_vm *vm, som_value receiver, size_t count,
                       const som_value *args, void *context) {
    (void)receiver; (void)context;
    int64_t n;
    if (count != 1 || !args || !som_get_int(args[0], &n) ||
        n > INT64_MAX/2 || n < INT64_MIN/2)
        return som_fail(vm, "twice: requires an integer in range");
    return som_int(vm, n*2);
}

int main(void) {
    if (som_abi_version() != SOM_ABI_VERSION) {
        fputs("incompatible SOM ABI version\n", stderr);
        return 1;
    }
    som_vm *vm = som_create(NULL);
    if (!vm) {
        fputs("could not create SOM VM\n", stderr);
        return 1;
    }
    const som_binding binding = {"Host", 1, "twice:", 1, twice, NULL};
    som_value host = som_load(vm, "Host = ( ---- twice: n = primitive )");
    som_value result = NULL;
    if (host && som_install(vm, SOM_ABI_VERSION, &binding, 1)) {
        som_value arg = som_int(vm, 21);
        if (arg) result = som_send(vm, host, "twice:", 1, &arg);
    }
    int64_t n;
    int ok = som_get_int(result, &n) && n == 42;
    if (ok) puts("42");
    else fprintf(stderr, "%s\n", result ? "twice: returned an unexpected result" : som_error(vm));
    som_destroy(vm);
    return !ok;
}
