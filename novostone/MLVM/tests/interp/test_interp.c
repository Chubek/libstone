#include <assert.h>
#include <string.h>
#include "mlvm/interp/interp.h"

int main(void)
{
    int payload_object, data_object;
    mlvm_interp_value payload = {&payload_object, "dict", 2, 1, 1, 0};
    mlvm_interp_value data = {&data_object, "int", 0, 0, 0, 0};
    const mlvm_interp_kernel *k = mlvm_interp_find("peephole");
    mlvm_interp_result r = mlvm_interp_run(k, NULL, payload, 1, data);
    assert(MLVM_INTERP_KERNEL_COUNT == 31);
    assert(k && !mlvm_interp_find("missing"));
    assert(r.kind == MLVM_INTERP_UNCHANGED_FOLD && r.value.object == &data_object);
    assert(r.operation_length == strlen("fold_adjacent"));
    r = mlvm_interp_run(k, "rewrite_stream", payload, 0, data);
    assert(r.kind == MLVM_INTERP_GENERIC && r.value.object == &payload_object);
    r = mlvm_interp_run(k, "fold", payload, 1, data);
    assert(r.kind == MLVM_INTERP_UNSUPPORTED && r.value.object == &payload_object);
    k = mlvm_interp_find("instruction_trace");
    r = mlvm_interp_run(k, NULL, payload, 1, data);
    assert(r.kind == MLVM_INTERP_VALIDATE && !r.valid);
    r = mlvm_interp_run(k, "validate_input", payload, 0, data);
    assert(r.valid);
    r = mlvm_interp_run(k, "summarize", payload, 0, data);
    assert(r.kind == MLVM_INTERP_SUMMARIZE && r.count == 2);
    r = mlvm_interp_run(k, "summarize", payload, 1, data);
    assert(r.count == 1);
    r = mlvm_interp_run(k, "normalize", payload, 1, data);
    assert(r.kind == MLVM_INTERP_NORMALIZE && r.value.object == &data_object);
    return 0;
}
