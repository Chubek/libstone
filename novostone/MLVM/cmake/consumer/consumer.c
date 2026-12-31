#include <MLVM/bekern/bekern.h>
#include <MLVM/dialect/registry.h>
#include <MLVM/ilkern/ilkern.h>
#include <MLVM/interop/lifetimes.h>
#include <MLVM/optimization/pgo_pipeline.h>

#include <stdio.h>

static int dialect_registry_works(void)
{
    const char *effects[] = {"pure"};
    const mlvm_dialect_operation operation = {
        .name = "sample.nop", .effects = {effects, 1}
    };
    const mlvm_dialect_descriptor dialect = {"sample", &operation, 1};
    const mlvm_dialect_instance instance = {.name = "sample.nop"};
    mlvm_dialect_registry *registry = mlvm_dialect_registry_create();
    int passed = registry &&
        mlvm_dialect_registry_register(registry, &dialect, NULL) == MLVM_DIALECT_OK &&
        mlvm_dialect_registry_verify(registry, &instance, NULL) == MLVM_DIALECT_OK;
    mlvm_dialect_registry_free(registry);
    return passed;
}

static int pgo_rejects_missing_function(void)
{
    mlvm_k_value *result = mlvm_pgo_compile_amd64(NULL, NULL);
    const mlvm_k_value *stage = mlvm_k_get(result, "stage");
    const mlvm_k_value *diagnostics = mlvm_k_get(result, "diagnostics");
    const mlvm_k_value *code = NULL;
    if (diagnostics && diagnostics->kind == MLVM_K_ARRAY && diagnostics->as.array.len == 1)
        code = mlvm_k_get(diagnostics->as.array.items[0], "code");
    const int rejected = stage && stage->kind == MLVM_K_STRING &&
                         !strcmp(stage->as.string, "place") &&
                         code && code->kind == MLVM_K_STRING &&
                         !strcmp(code->as.string, "invalid-cfg");
    mlvm_k_free(result);
    return rejected;
}

static int interop_promise_works(void)
{
    mlvm_interop_context *context = mlvm_interop_context_create(2);
    if (!context)
        return 0;
    mlvm_k_value *future = mlvm_interop_make_promise(context);
    mlvm_k_value *value = mlvm_k_integer(42);
    int passed = future && value &&
        mlvm_interop_resolve_promise(context, future, value) == MLVM_INTEROP_LIFETIME_OK &&
        mlvm_interop_forget_future(context, future) == MLVM_INTEROP_LIFETIME_OK;
    mlvm_k_free(value);
    mlvm_k_free(future);
    return mlvm_interop_context_destroy(context) == MLVM_INTEROP_LIFETIME_OK && passed;
}

int main(void)
{
    const char *name = "bekern.codegen.frame_lowering";
    mlvm_k_value *payload = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *options = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *slots = mlvm_k_new(MLVM_K_ARRAY);
    mlvm_k_value *result = NULL;
    int passed = 0;
    if (!mlvm_k_push(slots, mlvm_k_string("local")) ||
        !mlvm_k_object_set(payload, "slots", slots))
        goto done;
    slots = NULL;
    if (!mlvm_k_put(payload, "slot_size", mlvm_k_integer(8)) ||
        !mlvm_k_put(payload, "stack_alignment", mlvm_k_integer(16)) ||
        !mlvm_k_put(options, "operation", mlvm_k_string("compute_frame_size")))
        goto done;

    if (!mlvm_catalog_find(name) || !mlvm_catalog_find("ilkern.compose.pipeline"))
        goto done;
    result = mlvm_ilkern_run("ilkern.invalid", NULL, NULL);
    if (result)
        goto done;
    result = mlvm_bekern_run(name, payload, options);
    const mlvm_k_value *value = mlvm_k_get(mlvm_k_get(result, "result"), "value");
    const mlvm_k_value *size = mlvm_k_get(value, "size");
    passed = size && size->kind == MLVM_K_INTEGER && size->as.integer == 16 &&
             pgo_rejects_missing_function() && dialect_registry_works() && interop_promise_works();
done:
    mlvm_k_free(result);
    mlvm_k_free(slots);
    mlvm_k_free(options);
    mlvm_k_free(payload);
    if (!passed)
        fputs("installed MLVM failed a kernel, frame lowering, PGO, dialect, or interop check\n", stderr);
    return !passed;
}
