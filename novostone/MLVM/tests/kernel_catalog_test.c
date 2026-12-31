#include "MLVM/analyzer/modules.h"
#include "MLVM/backend/native_modules.h"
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

static void test_bekern_metadata(void) {
    const mlvm_catalog_entry *e = mlvm_bekern_arch_amd64_abi_entry();
    mlvm_k_value *advertisement = mlvm_catalog_advertisement(e);
    const mlvm_k_value *metadata = get(advertisement, "metadata");
    const mlvm_k_value *architecture = get(metadata, "architecture");
    const mlvm_k_value *registers = get(get(architecture, "registers"), "gpr");
    const mlvm_k_value *contract = get(metadata, "contract");
    const mlvm_k_value *invariants = get(contract, "invariants");
    const mlvm_k_value *operation = get(get(contract, "operation_contracts"), "classify_arg");
    mlvm_k_value *owned_metadata;

    str(get(metadata, "layer"), "bekern");
    str(get(metadata, "category"), "arch");
    str(get(metadata, "stage"), "backend");
    str(get(architecture, "isa"), "AMD64 / x86-64");
    str(get(architecture, "object_format"), "ELF64");
    assert(registers->kind == MLVM_K_ARRAY && registers->as.array.len == 16);
    str(registers->as.array.items[0], "rax");
    str(get(get(architecture, "abi"), "name"), "SysV AMD64");
    str(get(contract, "family"), "amd64");
    str(get(contract, "algorithm"), "amd64 abi");
    assert(get(contract, "deterministic")->kind == MLVM_K_BOOL);
    assert(get(contract, "deterministic")->as.boolean);
    assert(invariants->kind == MLVM_K_ARRAY && invariants->as.array.len == 2);
    str(invariants->as.array.items[0], "machine IR remains well-formed");
    str(invariants->as.array.items[1], "register and calling-convention constraints are preserved");
    str(get(operation, "name"), "classify_arg");
    str(get(operation, "failure"), "diagnostics");
    assert(get(operation, "pure")->kind == MLVM_K_BOOL);
    assert(get(operation, "pure")->as.boolean);
    mlvm_k_free(advertisement);

    e = mlvm_bekern_arch_bfd_targets_entry();
    owned_metadata = mlvm_catalog_metadata(e);
    str(get(owned_metadata, "tool"), "bfd");
    str(get(owned_metadata, "backend"), "object-format");
    mlvm_k_free(owned_metadata);

    e = mlvm_bekern_regalloc_linear_scan_entry();
    assert(!strcmp(mlvm_catalog_complexity(e), "O(V²)"));
}

static void test_lattice(void) {
    mlvm_k_value *metadata, *response;
    mlvm_k_value *p = mlvm_k_new(MLVM_K_OBJECT), *o = mlvm_k_new(MLVM_K_OBJECT);
    mlvm_k_value *left = mlvm_k_new(MLVM_K_ARRAY), *right = mlvm_k_new(MLVM_K_ARRAY);
    const mlvm_k_value *value, *result;
    mlvm_kernel k;
    assert(p && o && left && right);
    assert(mlvm_k_push(left, mlvm_k_string("x")));
    assert(mlvm_k_push(left, mlvm_k_string("y")));
    assert(mlvm_k_push(left, mlvm_k_string("x")));
    assert(mlvm_k_push(right, mlvm_k_string("z")));
    assert(mlvm_k_push(right, mlvm_k_string("x")));
    assert(mlvm_k_put(p, "left", left) && mlvm_k_put(p, "right", right));
    assert(mlvm_catalog_kernel(mlvm_support_lattice_ops_entry(), NULL, NULL, &k, &metadata));

    response = mlvm_kernel_run(&k, p, o);
    result = get(response, "result");
    str(get(result, "status"), "ok");
    value = get(result, "value");
    assert(value->kind == MLVM_K_ARRAY && value->as.array.len == 1);
    str(value->as.array.items[0], "x");
    mlvm_k_free(response);

    assert(mlvm_k_put(o, "operation", mlvm_k_string("compute_join")));
    response = mlvm_kernel_run(&k, p, o);
    value = get(get(response, "result"), "value");
    assert(value->kind == MLVM_K_ARRAY && value->as.array.len == 3);
    str(value->as.array.items[0], "x");
    str(value->as.array.items[1], "y");
    str(value->as.array.items[2], "z");
    mlvm_k_free(response);

    assert(mlvm_k_put(o, "operation", mlvm_k_string("check_partial_order")));
    response = mlvm_kernel_run(&k, p, o);
    value = get(get(response, "result"), "value");
    assert(value->kind == MLVM_K_BOOL && !value->as.boolean);
    mlvm_k_free(response);
    assert(mlvm_k_push(left, mlvm_k_integer(7)));
    response = mlvm_kernel_run(&k, p, o);
    result = get(response, "result");
    str(get(result, "status"), "error");
    str(get(get(result, "diagnostics")->as.array.items[0], "code"), "invalid-input");
    mlvm_k_free(response);
    mlvm_k_free(p); mlvm_k_free(o); mlvm_k_free(metadata);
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
        if (!strncmp(mlvm_catalog[i].name, "bekern.", 7)) {
            str(get(get(r, "metadata"), "layer"), "bekern");
            assert(!mlvm_catalog_kernel(&mlvm_catalog[i], NULL, NULL, &k, &metadata));
            assert(!metadata);
        }
        mlvm_k_free(r);
    }
    test_bekern_metadata();
    test_lattice();
    e = mlvm_concurrency_atomic_normalization_entry();
    assert(mlvm_catalog_kernel(e, NULL, NULL, &k, &metadata));
    assert(get(get(metadata, "bridge"), "patchable_to_arch")->as.boolean);
    p = mlvm_k_new(MLVM_K_OBJECT); o = mlvm_k_new(MLVM_K_OBJECT);
    assert(p && o && mlvm_k_put(p, "data", mlvm_k_integer(7)));
    r = mlvm_kernel_run(&k, p, o); assert(r);
    result = get(r, "result");
    str(get(result, "operation"), "normalize_atomic_ops");
    str(get(result, "status"), "error");
    str(get(get(result, "diagnostics")->as.array.items[0], "code"), "unimplemented-operation");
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

    e = mlvm_bekern_arch_amd64_abi_entry();
    assert(mlvm_catalog_kernel(e, custom, &calls, &k, &metadata));
    assert(mlvm_k_put(o, "operation", mlvm_k_string("lower_to_sysv")));
    r = mlvm_kernel_run(&k, p, o); assert(r && calls == 2);
    str(get(get(r, "result"), "value"), "lower_to_sysv");
    mlvm_k_free(r); mlvm_k_free(metadata);
    mlvm_k_free(p); mlvm_k_free(o);
    puts("kernel catalog tests passed");
    return 0;
}
