#include "MLVM/kernel.h"
#include <assert.h>
#include <stdio.h>

static const mlvm_k_value *get(const mlvm_k_value *v, const char *key) {
    const mlvm_k_value *r = mlvm_k_get(v, key);
    assert(r); return r;
}
static void is_string(const mlvm_k_value *v, const char *s) {
    assert(v->kind == MLVM_K_STRING && !strcmp(v->as.string, s));
}
static mlvm_k_value *invalid(const char *op, const mlvm_k_value *p,
                             const mlvm_k_value *o, void *ctx, const char **error) {
    (void)op; (void)p; (void)o; (void)ctx;
    *error = "bad input"; return NULL;
}
int main(void) {
    const char *ops[] = {" validate ", "validate", "", "summarize", "build_cfg", "fold", "other"};
    mlvm_kernel k = {0};
    mlvm_k_value *p = mlvm_k_new(MLVM_K_OBJECT), *o = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *r, *arr;
    const mlvm_k_value *res, *v;
    k.name = " example.test "; k.category = " compiler "; k.stage = " pass ";
    k.description = " "; k.operations = ops; k.operation_count = 6;
    assert(p && o);
    assert(mlvm_k_put(p, "z", mlvm_k_number(3)));
    assert(mlvm_k_put(p, "a", mlvm_k_bool(1)));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    is_string(get(r, "kernel"), "example.test");
    is_string(get(r, "description"), "example.test langsys kernel");
    assert(get(r, "operations")->as.array.len == 4);
    res = get(r, "result"); is_string(get(res, "status"), "ok");
    v = get(res, "value"); assert(get(v, "valid")->as.boolean);
    is_string(get(v, "type"), "dict");
    assert(mlvm_k_put(p, "new", mlvm_k_bool(0)));
    assert(!mlvm_k_get(get(r, "payload"), "new"));
    mlvm_k_free(r);

    assert(mlvm_k_put(o, "operation", mlvm_k_string("summarize")));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    v = get(get(r, "result"), "value");
    is_string(get(v, "keys")->as.array.items[0], "a");
    assert(get(v, "count")->as.integer == 3);
    mlvm_k_free(r);

    arr = mlvm_k_new(MLVM_K_ARRAY); assert(arr);
    assert(mlvm_k_push(arr, mlvm_k_string("first")));
    assert(mlvm_k_push(arr, mlvm_k_string("second")));
    assert(mlvm_k_put(p, "data", arr));
    assert(mlvm_k_put(o, "operation", mlvm_k_string("build_cfg")));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    v = get(get(r, "result"), "value");
    assert(get(v, "nodes")->as.array.len == 2);
    assert(get(v, "edges")->as.array.len == 1);
    assert(get(v, "edges")->as.array.items[0]->as.array.items[1]->as.integer == 1);
    mlvm_k_free(r);

    assert(mlvm_k_put(o, "operation", mlvm_k_string("absent")));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    res = get(r, "result"); is_string(get(res, "status"), "error");
    is_string(get(get(res, "diagnostics")->as.array.items[0], "code"), "unsupported-operation");
    assert(get(res, "value")->kind == MLVM_K_OBJECT);
    mlvm_k_free(r);

    assert(mlvm_k_put(o, "operation", mlvm_k_string("fold")));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    res = get(r, "result");
    is_string(get(res, "status"), "error");
    is_string(get(get(res, "diagnostics")->as.array.items[0], "code"), "unimplemented-operation");
    mlvm_k_free(r);

    k.executor = invalid;
    r = mlvm_kernel_run(&k, p, o); assert(r);
    res = get(r, "result");
    is_string(get(res, "status"), "error");
    is_string(get(get(res, "diagnostics")->as.array.items[0], "code"), "invalid-input");
    mlvm_k_free(r);
    mlvm_k_free(p); mlvm_k_free(o);
    puts("kernel tests passed");
    return 0;
}
