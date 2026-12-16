#include "MLVM/analyzer/modules.h"
#include "MLVM/concurrency/modules.h"
#include "MLVM/extcc/modules.h"
#include "MLVM/ffi/modules.h"
#include "MLVM/generator/modules.h"
#include "MLVM/interop/modules.h"
#include "MLVM/interp/modules.h"
#include "MLVM/intrinsics/modules.h"
#include "MLVM/ir/modules.h"
#include "MLVM/memory/modules.h"
#include "MLVM/optimization/modules.h"
#include "MLVM/polyhedral/modules.h"
#include "MLVM/runtime/modules.h"
#include "MLVM/support/modules.h"
#include "MLVM/transformer/modules.h"
#include "MLVM/validator/modules.h"
#include <assert.h>
#include <stdio.h>

static const mlvm_k_value *get(const mlvm_k_value *v, const char *key) {
    const mlvm_k_value *r = mlvm_k_get(v, key);
    assert(r); return r;
}
static void str(const mlvm_k_value *v, const char *s) {
    assert(v->kind == MLVM_K_STRING && !strcmp(v->as.string, s));
}
static mlvm_k_value *custom(const char *op, const mlvm_k_value *p,
                            const mlvm_k_value *o, void *ctx, const char **error) {
    (void)p; (void)o; (void)error;
    ++*(int *)ctx;
    return mlvm_k_string(op);
}
int main(void) {
    const mlvm_catalog_entry *e;
    mlvm_kernel k;
    mlvm_k_value *metadata, *p, *o, *r;
    const mlvm_k_value *contract, *result, *capabilities, *advertised_metadata;
    int calls = 0;
    size_t i;
    for (i = 0; i < MLVM_CATALOG_COUNT; ++i) {
        metadata = mlvm_catalog_metadata(&mlvm_catalog[i]);
        assert(metadata);
        contract = get(metadata, "contract");
        str(get(contract, "complexity"), mlvm_catalog_complexity(&mlvm_catalog[i]));
        assert(get(get(contract, "operation_contracts"),
                   mlvm_catalog[i].operations[0]));
        mlvm_k_free(metadata);
        r = mlvm_catalog_advertisement(&mlvm_catalog[i]);
        assert(r);
        str(get(r, "name"), mlvm_catalog[i].name);
        str(get(r, "version"), "1.0.0");
        capabilities = get(r, "capabilities");
        assert(get(capabilities, "operations")->as.array.len == mlvm_catalog[i].operation_count);
        assert(get(get(capabilities, "operation_contracts"), mlvm_catalog[i].operations[0]));
        assert(get(get(r, "resources"), "memory_mb")->as.integer == 64);
        mlvm_k_free(r);
    }
    e = mlvm_concurrency_atomic_normalization_entry();
    assert(mlvm_catalog_kernel(e, NULL, NULL, &k, &metadata));
    assert(get(get(metadata, "bridge"), "patchable_to_arch")->as.boolean);
    p = mlvm_k_new(MLVM_K_OBJECT); o = mlvm_k_new(MLVM_K_OBJECT);
    assert(p && o && mlvm_k_put(p, "data", mlvm_k_integer(7)));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    str(get(get(r, "result"), "operation"), "normalize_atomic_ops");
    assert(get(get(r, "result"), "value"));
    assert(get(get(r, "metadata"), "contract"));
    mlvm_k_free(r); mlvm_k_free(metadata);

    e = mlvm_validator_type_soundness_entry();
    assert(mlvm_catalog_kernel(e, NULL, NULL, &k, &metadata));
    assert(mlvm_k_put(o, "operation", mlvm_k_string("normalize")));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    result = get(get(r, "result"), "value");
    assert(get(result, "data")->as.integer == 7);
    assert(!mlvm_k_get(result, "normalized"));
    mlvm_k_free(r); mlvm_k_free(metadata);

    e = mlvm_polyhedral_schedule_entry();
    r = mlvm_catalog_advertisement(e);
    assert(r);
    capabilities = get(r, "capabilities");
    advertised_metadata = get(r, "metadata");
    assert(get(capabilities, "operations")->as.array.len == e->operation_count);
    assert(get(advertised_metadata, "operations")->as.array.len == 5);
    str(get(advertised_metadata, "complexity"), "ISL-dependent");
    mlvm_k_free(r);
    assert(!mlvm_catalog_kernel(e, NULL, NULL, &k, &metadata));
    assert(mlvm_catalog_kernel(e, custom, &calls, &k, &metadata));
    contract = get(metadata, "contract");
    str(get(contract, "backend"), "islpy");
    str(get(metadata, "backend_family"), "polly");
    assert(get(metadata, "operations")->as.array.len == 5);
    assert(mlvm_k_put(o, "operation", mlvm_k_string("compute_schedule")));
    r = mlvm_kernel_run(&k, p, o); assert(r && calls == 1);
    str(get(get(r, "result"), "value"), "compute_schedule");
    mlvm_k_free(r); mlvm_k_free(metadata);
    mlvm_k_free(p); mlvm_k_free(o);
    puts("kernel catalog tests passed");
    return 0;
}
