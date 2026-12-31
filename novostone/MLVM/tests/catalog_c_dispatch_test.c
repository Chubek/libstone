#include "MLVM/ir/compiler.h"
#include "MLVM/memory/modules.h"

#include <stdio.h>
#include <string.h>

int main(void)
{
    const mlvm_catalog_entry *entry = mlvm_memory_layout_entry();
    mlvm_k_value *payload = mlvm_k_new(MLVM_K_OBJECT), *options = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *element = mlvm_k_new(MLVM_K_OBJECT), *envelope = NULL;
    const mlvm_k_value *result, *status, *size;
    int ok = 0;
    if (!payload || !options || !element ||
        !mlvm_k_put(element, "size", mlvm_k_integer(3)) ||
        !mlvm_k_put(element, "alignment", mlvm_k_integer(4)))
        goto exit;
    /* mlvm_k_put consumes the value on failure as well as success. */
    ok = mlvm_k_put(payload, "element", element);
    element = NULL;
    if (!ok || !mlvm_k_put(payload, "count", mlvm_k_integer(5)) ||
        !mlvm_k_put(options, "operation", mlvm_k_string("layout_array"))) {
        ok = 0;
        goto exit;
    }

    envelope = mlvm_ilkern_run(entry->name, payload, options);
    result = mlvm_k_get(envelope, "result");
    status = mlvm_k_get(result, "status");
    size = mlvm_k_get(mlvm_k_get(result, "value"), "size");
    ok = status && status->kind == MLVM_K_STRING && strcmp(status->as.string, "ok") == 0 &&
        size && size->kind == MLVM_K_INTEGER && size->as.integer == 20;
exit:
    if (!ok)
        fputs("native C catalog array layout did not return 20 bytes\n", stderr);
    mlvm_k_free(envelope);
    mlvm_k_free(element);
    mlvm_k_free(options);
    mlvm_k_free(payload);
    return ok ? 0 : 1;
}
