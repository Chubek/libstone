#include <assert.h>
#include <string.h>
#include "MLVM/runtime/langsys.h"

int main(void) {
    const char *keys[] = {"z", "a"};
    mlvm_rt_value values[] = {{MLVM_RT_INT, 0, NULL, NULL}, {MLVM_RT_NONE, 0, NULL, NULL}};
    mlvm_rt_value data = {MLVM_RT_DICT, 2, keys, values};
    const char *payload_keys[] = {"data"};
    mlvm_rt_value payload = {MLVM_RT_DICT, 1, payload_keys, &data};
    const char *sorted[2];
    const mlvm_rt_kernel *extra = mlvm_rt_find_kernel("langsys.runtime.safepoint");
    const mlvm_rt_kernel *escape = mlvm_rt_find_kernel("langsys.memory.escape_tracking");
    mlvm_rt_result r;
    size_t i, j;
    assert(MLVM_RT_KERNEL_COUNT == 15 && extra && escape);
    for (i = 0; i < MLVM_RT_KERNEL_COUNT; ++i) {
        assert(mlvm_rt_find_kernel(mlvm_rt_kernels[i].name) == &mlvm_rt_kernels[i]);
        for (j = 0; j < mlvm_rt_kernels[i].operation_count; ++j) {
            r = mlvm_rt_run(&mlvm_rt_kernels[i], &payload, mlvm_rt_kernels[i].operations[j], sorted, 2);
            assert(r.kind != MLVM_RT_UNSUPPORTED && r.kind != MLVM_RT_INVALID_ARGUMENT);
            assert(r.data == &data);
        }
    }
    r = mlvm_rt_run(extra, &payload, "summarize", sorted, 2);
    assert(r.kind == MLVM_RT_SUMMARY && r.count == 2);
    assert(!strcmp(sorted[0], "a") && !strcmp(sorted[1], "z"));
    r = mlvm_rt_run(extra, &payload, "normalize", sorted, 1);
    assert(r.kind == MLVM_RT_BUFFER_TOO_SMALL && r.count == 2);
    r = mlvm_rt_run(extra, &payload, "normalize", sorted, 2);
    assert(r.kind == MLVM_RT_NORMALIZED && !r.has_normalized_flag);
    r = mlvm_rt_run(escape, &payload, "propagate_escape", sorted, 2);
    assert(r.kind == MLVM_RT_UNIMPLEMENTED);
    r = mlvm_rt_run(escape, &payload, "summarize", sorted, 2);
    assert(r.kind == MLVM_RT_SUMMARY && r.count == 2);
    r = mlvm_rt_run(extra, &payload, "missing", sorted, 2);
    assert(r.kind == MLVM_RT_UNSUPPORTED && r.data == &payload);
    data.kind = MLVM_RT_NONE;
    r = mlvm_rt_run(extra, &payload, NULL, NULL, 0);
    assert(r.kind == MLVM_RT_VALIDATION && !r.valid && !strcmp(r.type_name, "NoneType"));
    r = mlvm_rt_run(extra, &payload, "summarize", NULL, 0);
    assert(r.kind == MLVM_RT_SUMMARY && r.count == 1);
    r = mlvm_rt_run(extra, NULL, NULL, NULL, 0);
    assert(r.kind == MLVM_RT_VALIDATION && r.valid);
    assert(mlvm_rt_run(extra, &data, NULL, NULL, 0).kind == MLVM_RT_INVALID_ARGUMENT);
    {
        const char *bad_keys[] = {"data", NULL};
        mlvm_rt_value bad_items[] = {{MLVM_RT_INT, 0, NULL, NULL},
                                     {MLVM_RT_INT, 0, NULL, NULL}};
        mlvm_rt_value bad = {MLVM_RT_DICT, 2, bad_keys, bad_items};
        mlvm_rt_kernel invalid = {"bad", "runtime", "analysis", NULL, 1, 0};
        assert(mlvm_rt_run(extra, &bad, NULL, NULL, 0).kind == MLVM_RT_INVALID_ARGUMENT);
        bad_keys[1] = "data";
        assert(mlvm_rt_run(extra, &bad, NULL, NULL, 0).kind == MLVM_RT_INVALID_ARGUMENT);
        assert(mlvm_rt_run(&invalid, NULL, NULL, NULL, 0).kind == MLVM_RT_INVALID_ARGUMENT);
        bad_keys[0] = "x";
        bad_keys[1] = NULL;
        payload.items = &bad;
        assert(mlvm_rt_run(extra, &payload, "validate_input", NULL, 0).kind == MLVM_RT_INVALID_ARGUMENT);
        bad_keys[1] = "x";
        assert(mlvm_rt_run(extra, &payload, "summarize", sorted, 2).kind == MLVM_RT_INVALID_ARGUMENT);
    }
    return 0;
}
