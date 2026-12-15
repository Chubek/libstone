#include <assert.h>
#include <string.h>
#include "MLVM/extcc/extcc.h"

int main(void)
{
    int object = 0, datum = 1;
    mlvm_extcc_value payload = {&object, MLVM_EXTCC_MAPPING, "dict"};
    mlvm_extcc_value data = {&datum, MLVM_EXTCC_LIST, "list"};
    const mlvm_extcc_kernel *k = mlvm_extcc_find("langsys.extcc.xsem");
    mlvm_extcc_result r;
    assert(MLVM_EXTCC_KERNEL_COUNT == 10 && k);
    assert(!mlvm_extcc_find("missing"));
    assert(mlvm_extcc_has_operation(k, "propagate_attributes"));
    assert(!mlvm_extcc_has_operation(k, "propagate"));
    r = mlvm_extcc_run(k, NULL, payload, 0, data);
    assert(r.kind == MLVM_EXTCC_EXECUTED && r.data.value == &object);
    assert(r.operation_length == strlen("register_semantic_rule"));
    r = mlvm_extcc_run(k, "propagate_attributes", payload, 1, data);
    assert(r.kind == MLVM_EXTCC_PROPAGATION && !r.changed && r.data.value == &datum);
    r = mlvm_extcc_run(k, "unknown", payload, 1, data);
    assert(r.kind == MLVM_EXTCC_UNSUPPORTED && r.data.value == &object);
    k = mlvm_extcc_find("langsys.extcc.xst");
    r = mlvm_extcc_run(k, "validate_extension_schema", payload, 1, data);
    assert(r.kind == MLVM_EXTCC_VALIDATION && r.valid);
    data.kind = MLVM_EXTCC_OTHER;
    data.type_name = "NoneType";
    r = mlvm_extcc_run(k, "validate_extension_schema", payload, 1, data);
    assert(r.kind == MLVM_EXTCC_VALIDATION && !r.valid);
    r = mlvm_extcc_run(k, NULL, data, 0, data);
    assert(r.kind == MLVM_EXTCC_INVALID_ARGUMENT);
    k = mlvm_extcc_find("langsys.support.call_graph");
    r = mlvm_extcc_run(k, "compute_scc", payload, 1, data);
    assert(r.kind == MLVM_EXTCC_EXECUTED && r.data.value == &datum);
    return 0;
}
