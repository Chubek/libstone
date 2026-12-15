#include <assert.h>
#include <string.h>
#include "mlvm/interop/kernels.h"

int main(void)
{
    mlvm_interop_value payload = {MLVM_INTEROP_MAPPING, "dict", NULL, 2, 1};
    mlvm_interop_value scalar = {MLVM_INTEROP_OTHER, "int", NULL, 0, 0};
    mlvm_interop_value list = {MLVM_INTEROP_LIST, "list", NULL, 3, 1};
    const mlvm_interop_kernel *k = mlvm_interop_find("langsys.ffi.ownership_transfer");
    mlvm_interop_result r;
    assert(MLVM_INTEROP_KERNEL_COUNT == 17 && k);
    r = mlvm_interop_run(k, NULL, payload, &scalar);
    assert(r.kind == MLVM_INTEROP_VALIDATE && !r.valid);
    r = mlvm_interop_run(k, "validate_input", payload, &list);
    assert(r.valid && strcmp(r.data.type_name, "list") == 0);
    r = mlvm_interop_run(k, "summarize", payload, &list);
    assert(r.kind == MLVM_INTEROP_SUMMARIZE && r.count == 3);
    r = mlvm_interop_run(k, "summarize", payload, &scalar);
    assert(r.count == 1);
    r = mlvm_interop_run(k, "normalize", payload, NULL);
    assert(r.kind == MLVM_INTEROP_NORMALIZE && r.data.kind == MLVM_INTEROP_MAPPING);
    r = mlvm_interop_run(k, "retain", payload, &scalar);
    assert(r.kind == MLVM_INTEROP_UNSUPPORTED && r.data.kind == MLVM_INTEROP_MAPPING);
    k = mlvm_interop_find("langsys.interop.ownership_bridge");
    r = mlvm_interop_run(k, "retain", payload, &scalar);
    assert(r.kind == MLVM_INTEROP_PASSTHROUGH && r.data.kind == MLVM_INTEROP_OTHER);
    r = mlvm_interop_run(k, "validate_lifetime", payload, NULL);
    assert(r.kind == MLVM_INTEROP_VALIDATE && r.valid);
    assert(!mlvm_interop_find("missing"));
    return 0;
}
