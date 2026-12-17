#ifndef MLVM_KERNEL_H
#define MLVM_KERNEL_H

/*
 * Small, header-only C interface to the langsys kernel protocol.
 *
 * Values are owned trees: constructors, clone, object_set and array_append
 * allocate; object_set/array_append take ownership ONLY on success. Never
 * share children between trees. mlvm_k_free releases a complete tree.
 * The kernel borrows its strings, arrays, metadata and executor context for
 * its lifetime. A run returns a new tree; its inputs remain caller-owned.
 *
 * The C value domain is JSON (not arbitrary Python objects, tuples or sets).
 * A NULL pointer means allocation failure or absent argument, not JSON null.
 * No globals are used, so separate kernel instances can run concurrently if
 * their executor and inputs are safe for concurrent access.
 */
#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    MLVM_K_NULL, MLVM_K_BOOL, MLVM_K_INTEGER, MLVM_K_NUMBER, MLVM_K_STRING,
    MLVM_K_ARRAY, MLVM_K_OBJECT
} mlvm_k_kind;

typedef struct mlvm_k_value mlvm_k_value;
struct mlvm_k_value {
    mlvm_k_kind kind;
    union {
        int boolean;
        long long integer;
        double number;
        char *string;
        struct { mlvm_k_value **items; size_t len; } array;
        struct { char **keys; mlvm_k_value **values; size_t len; } object;
    } as;
};

static inline char *mlvm_k_strdup(const char *s) {
    size_t n; char *p;
    if (!s) return NULL;
    n = strlen(s) + 1; p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}
static inline mlvm_k_value *mlvm_k_new(mlvm_k_kind kind) {
    mlvm_k_value *v = (mlvm_k_value *)calloc(1, sizeof(*v));
    if (v) v->kind = kind;
    return v;
}
static inline mlvm_k_value *mlvm_k_string(const char *s) {
    mlvm_k_value *v = mlvm_k_new(MLVM_K_STRING);
    if (!v) return NULL;
    v->as.string = mlvm_k_strdup(s);
    if (!v->as.string) { free(v); return NULL; }
    return v;
}
static inline mlvm_k_value *mlvm_k_bool(int b) {
    mlvm_k_value *v = mlvm_k_new(MLVM_K_BOOL);
    if (v) v->as.boolean = !!b;
    return v;
}
static inline mlvm_k_value *mlvm_k_number(double n) {
    mlvm_k_value *v = mlvm_k_new(MLVM_K_NUMBER);
    if (v) v->as.number = n;
    return v;
}
static inline mlvm_k_value *mlvm_k_integer(long long n) {
    mlvm_k_value *v = mlvm_k_new(MLVM_K_INTEGER);
    if (v) v->as.integer = n;
    return v;
}
static inline void mlvm_k_free(mlvm_k_value *v) {
    size_t i;
    if (!v) return;
    if (v->kind == MLVM_K_STRING) free(v->as.string);
    if (v->kind == MLVM_K_ARRAY) {
        for (i = 0; i < v->as.array.len; ++i) mlvm_k_free(v->as.array.items[i]);
        free(v->as.array.items);
    }
    if (v->kind == MLVM_K_OBJECT) {
        for (i = 0; i < v->as.object.len; ++i) {
            free(v->as.object.keys[i]); mlvm_k_free(v->as.object.values[i]);
        }
        free(v->as.object.keys); free(v->as.object.values);
    }
    free(v);
}
static inline int mlvm_k_array_append(mlvm_k_value *a, mlvm_k_value *v) {
    mlvm_k_value **p;
    if (!a || a->kind != MLVM_K_ARRAY || !v) return 0;
    p = (mlvm_k_value **)realloc(a->as.array.items, (a->as.array.len + 1) * sizeof(*p));
    if (!p) return 0;
    a->as.array.items = p; p[a->as.array.len++] = v; return 1;
}
static inline const mlvm_k_value *mlvm_k_get(const mlvm_k_value *o, const char *key) {
    size_t i;
    if (!o || o->kind != MLVM_K_OBJECT || !key) return NULL;
    for (i = 0; i < o->as.object.len; ++i)
        if (!strcmp(o->as.object.keys[i], key)) return o->as.object.values[i];
    return NULL;
}
static inline int mlvm_k_object_set(mlvm_k_value *o, const char *key, mlvm_k_value *v) {
    size_t i, n; char *copy; char **keys; mlvm_k_value **values;
    if (!o || o->kind != MLVM_K_OBJECT || !key || !v) return 0;
    for (i = 0; i < o->as.object.len; ++i) if (!strcmp(o->as.object.keys[i], key)) {
        if (o->as.object.values[i] != v) mlvm_k_free(o->as.object.values[i]);
        o->as.object.values[i] = v; return 1;
    }
    copy = mlvm_k_strdup(key); if (!copy) return 0;
    n = o->as.object.len + 1;
    keys = (char **)realloc(o->as.object.keys, n * sizeof(*keys));
    if (!keys) { free(copy); return 0; }
    o->as.object.keys = keys;
    values = (mlvm_k_value **)realloc(o->as.object.values, n * sizeof(*values));
    if (!values) { free(copy); return 0; }
    o->as.object.values = values; keys[n-1] = copy; values[n-1] = v;
    o->as.object.len = n; return 1;
}
/* Convenience setters consume v even when allocation fails. */
static inline int mlvm_k_put(mlvm_k_value *o, const char *key, mlvm_k_value *v) {
    if (!v) return 0;
    if (!mlvm_k_object_set(o, key, v)) { mlvm_k_free(v); return 0; }
    return 1;
}
static inline int mlvm_k_push(mlvm_k_value *a, mlvm_k_value *v) {
    if (!v) return 0;
    if (!mlvm_k_array_append(a, v)) { mlvm_k_free(v); return 0; }
    return 1;
}
static inline mlvm_k_value *mlvm_k_clone(const mlvm_k_value *v) {
    mlvm_k_value *r; size_t i;
    if (!v) return NULL;
    r = mlvm_k_new(v->kind); if (!r) return NULL;
    switch (v->kind) {
    case MLVM_K_BOOL: r->as.boolean = v->as.boolean; break;
    case MLVM_K_INTEGER: r->as.integer = v->as.integer; break;
    case MLVM_K_NUMBER: r->as.number = v->as.number; break;
    case MLVM_K_STRING:
        r->as.string = mlvm_k_strdup(v->as.string);
        if (!r->as.string) goto fail;
        break;
    case MLVM_K_ARRAY:
        for (i = 0; i < v->as.array.len; ++i)
            if (!mlvm_k_push(r, mlvm_k_clone(v->as.array.items[i]))) goto fail;
        break;
    case MLVM_K_OBJECT:
        for (i = 0; i < v->as.object.len; ++i)
            if (!mlvm_k_put(r, v->as.object.keys[i], mlvm_k_clone(v->as.object.values[i]))) goto fail;
        break;
    case MLVM_K_NULL: break;
    }
    return r;
fail: mlvm_k_free(r); return NULL;
}

/*
 * Executor returns a newly allocated value on success. On invalid input,
 * return NULL and set *error to a borrowed message; the runner emits the
 * invalid-input diagnostic. NULL with *error == NULL signals allocation
 * failure and makes the run fail. The executor must not mutate its inputs.
 */
typedef mlvm_k_value *(*mlvm_k_executor)(const char *, const mlvm_k_value *,
                                        const mlvm_k_value *, void *, const char **error);
typedef struct {
    const char *name, *category, *stage, *description;
    const char *const *operations; size_t operation_count;
    const char *const *input_types; size_t input_count;
    const char *const *output_types; size_t output_count;
    const mlvm_k_value *metadata;
    mlvm_k_executor executor; void *context;
} mlvm_kernel;

static inline char *mlvm_k_trim(const char *s) {
    const char *end; size_t n; char *r;
    if (!s) return NULL;
    while (*s && isspace((unsigned char)*s)) ++s;
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) --end;
    n = (size_t)(end - s); r = (char *)malloc(n + 1);
    if (r) { memcpy(r, s, n); r[n] = 0; }
    return r;
}
/* Stable, trimmed, unique string arrays. */
static inline mlvm_k_value *mlvm_k_unique(const char *const *items, size_t count) {
    mlvm_k_value *a = mlvm_k_new(MLVM_K_ARRAY); size_t i, j;
    if (!a || (count && !items)) { mlvm_k_free(a); return NULL; }
    for (i = 0; i < count; ++i) {
        char *s = mlvm_k_trim(items[i]);
        if (!s) { mlvm_k_free(a); return NULL; }
        for (j = 0; j < a->as.array.len; ++j)
            if (!strcmp(s, a->as.array.items[j]->as.string)) break;
        if (*s && j == a->as.array.len && !mlvm_k_push(a, mlvm_k_string(s))) {
            free(s); mlvm_k_free(a); return NULL;
        }
        free(s);
    }
    return a;
}

/* Returns an owned copy, or an empty object when no contract is declared. */
static inline mlvm_k_value *mlvm_kernel_contract(const mlvm_kernel *kernel)
{
    const mlvm_k_value *contract;
    if (!kernel) return NULL;
    contract = mlvm_k_get(kernel->metadata, "contract");
    return contract ? mlvm_k_clone(contract) : mlvm_k_new(MLVM_K_OBJECT);
}

/* Returns an owned advertisement. Kernel metadata overrides the standard
 * metadata fields; capabilities always use the declared operation and types. */
static inline mlvm_k_value *mlvm_kernel_advertisement(const mlvm_kernel *kernel)
{
    mlvm_k_value *result, *capabilities, *resources, *metadata, *operations;
    const mlvm_k_value *contract, *algorithm, *complexity, *operation_contracts;
    const char *stem, *layer = "langsys";
    size_t i;
    if (!kernel || !kernel->name || !kernel->category || !kernel->stage) return NULL;
    result = mlvm_k_new(MLVM_K_OBJECT);
    capabilities = mlvm_k_new(MLVM_K_OBJECT);
    resources = mlvm_k_new(MLVM_K_OBJECT);
    metadata = mlvm_k_new(MLVM_K_OBJECT);
    operations = mlvm_k_unique(kernel->operations, kernel->operation_count);
    contract = mlvm_k_get(kernel->metadata, "contract");
    algorithm = mlvm_k_get(contract, "algorithm");
    complexity = mlvm_k_get(contract, "complexity");
    operation_contracts = mlvm_k_get(contract, "operation_contracts");
    stem = strrchr(kernel->name, '.');
    stem = stem ? stem + 1 : kernel->name;
    if (!strncmp(kernel->name, "ilkern.", 7)) layer = "ilkern";
    if (!strncmp(kernel->name, "bekern.", 7)) layer = "bekern";
    if (!result || !capabilities || !resources || !metadata || !operations ||
        !mlvm_k_put(result, "name", mlvm_k_string(kernel->name)) ||
        !mlvm_k_put(result, "version", mlvm_k_string("1.0.0")) ||
        !mlvm_k_put(result, "endpoints", mlvm_k_new(MLVM_K_OBJECT)) ||
        !mlvm_k_put(capabilities, "operations", mlvm_k_clone(operations)) ||
        !mlvm_k_put(capabilities, "input_types",
                   mlvm_k_unique(kernel->input_types, kernel->input_count)) ||
        !mlvm_k_put(capabilities, "output_types",
                   mlvm_k_unique(kernel->output_types, kernel->output_count)) ||
        !mlvm_k_put(capabilities, "operation_contracts",
                   operation_contracts ? mlvm_k_clone(operation_contracts) :
                   mlvm_k_new(MLVM_K_OBJECT)) ||
        !mlvm_k_put(resources, "memory_mb", mlvm_k_integer(64)) ||
        !mlvm_k_put(resources, "compute_intensity", mlvm_k_string("medium")) ||
        !mlvm_k_put(metadata, "layer", mlvm_k_string(layer)) ||
        !mlvm_k_put(metadata, "category", mlvm_k_string(kernel->category)) ||
        !mlvm_k_put(metadata, "stage", mlvm_k_string(kernel->stage)) ||
        !mlvm_k_put(metadata, "operations", mlvm_k_clone(operations)) ||
        !mlvm_k_put(metadata, "algorithm", algorithm ? mlvm_k_clone(algorithm) :
                   mlvm_k_string(stem)) ||
        !mlvm_k_put(metadata, "complexity", complexity ? mlvm_k_clone(complexity) :
                   mlvm_k_string("O(n)")))
        goto fail;
    if (kernel->metadata && kernel->metadata->kind == MLVM_K_OBJECT) {
        for (i = 0; i < kernel->metadata->as.object.len; ++i) {
            if (!mlvm_k_put(metadata, kernel->metadata->as.object.keys[i],
                            mlvm_k_clone(kernel->metadata->as.object.values[i])))
                goto fail;
        }
    }
    if (!mlvm_k_object_set(result, "capabilities", capabilities)) goto fail;
    capabilities = NULL;
    if (!mlvm_k_object_set(result, "resources", resources)) goto fail;
    resources = NULL;
    if (!mlvm_k_object_set(result, "metadata", metadata)) goto fail;
    mlvm_k_free(operations);
    return result;

fail:
    mlvm_k_free(capabilities);
    mlvm_k_free(resources);
    mlvm_k_free(metadata);
    mlvm_k_free(operations);
    mlvm_k_free(result);
    return NULL;
}

static inline const char *mlvm_k_type(const mlvm_k_value *v) {
    switch (v->kind) {
    case MLVM_K_NULL: return "NoneType";
    case MLVM_K_BOOL: return "bool";
    case MLVM_K_INTEGER: return "int";
    case MLVM_K_NUMBER: return "float";
    case MLVM_K_STRING: return "str";
    case MLVM_K_ARRAY: return "list";
    case MLVM_K_OBJECT: return "dict";
    }
    return "";
}
static inline int mlvm_k_cmp_strings(const void *a, const void *b) {
    const mlvm_k_value *const *x = (const mlvm_k_value *const *)a;
    const mlvm_k_value *const *y = (const mlvm_k_value *const *)b;
    return strcmp((*x)->as.string, (*y)->as.string);
}
/* Explicit legacy reference projection. This does not execute compiler passes. */
static inline mlvm_k_value *mlvm_k_default(const char *op, const mlvm_k_value *payload) {
    const mlvm_k_value *data = mlvm_k_get(payload, "data");
    mlvm_k_value *r = mlvm_k_new(MLVM_K_OBJECT), *a = NULL, *b = NULL;
    size_t i, n;
    if (!r) return NULL;
    if (!data) data = payload;
    if (strstr(op, "validate")) {
        if (!mlvm_k_put(r, "valid", mlvm_k_bool(data->kind == MLVM_K_OBJECT || data->kind == MLVM_K_ARRAY)) ||
            !mlvm_k_put(r, "type", mlvm_k_string(mlvm_k_type(data)))) goto fail;
    } else if (strstr(op, "summar") || !strncmp(op, "describe", 8)) {
        if (data->kind == MLVM_K_OBJECT) {
            a = mlvm_k_new(MLVM_K_ARRAY); if (!a) goto fail;
            for (i = 0; i < data->as.object.len; ++i)
                if (!mlvm_k_push(a, mlvm_k_string(data->as.object.keys[i]))) goto fail;
            if (a->as.array.len > 1)
                qsort(a->as.array.items, a->as.array.len, sizeof(*a->as.array.items), mlvm_k_cmp_strings);
            if (!mlvm_k_object_set(r, "keys", a)) goto fail;
            a = NULL;
            n = data->as.object.len;
        } else {
            n = data->kind == MLVM_K_ARRAY ? data->as.array.len :
                data->kind == MLVM_K_STRING ? strlen(data->as.string) : 1;
            if (!mlvm_k_put(r, "type", mlvm_k_string(mlvm_k_type(data)))) goto fail;
        }
        if (!mlvm_k_put(r, "count", mlvm_k_integer((long long)n))) goto fail;
    } else if (strstr(op, "normalize")) {
        if (data->kind == MLVM_K_OBJECT) {
            a = mlvm_k_new(MLVM_K_ARRAY); b = mlvm_k_new(MLVM_K_OBJECT);
            if (!a || !b) goto fail;
            for (i = 0; i < data->as.object.len; ++i)
                if (!mlvm_k_push(a, mlvm_k_string(data->as.object.keys[i]))) goto fail;
            if (a->as.array.len > 1)
                qsort(a->as.array.items, a->as.array.len, sizeof(*a->as.array.items), mlvm_k_cmp_strings);
            for (i = 0; i < a->as.array.len; ++i) {
                const char *key = a->as.array.items[i]->as.string;
                if (!mlvm_k_put(b, key, mlvm_k_clone(mlvm_k_get(data, key)))) goto fail;
            }
            if (!mlvm_k_object_set(r, "data", b)) goto fail;
            b = NULL; mlvm_k_free(a); a = NULL;
        } else if (!mlvm_k_put(r, "data", mlvm_k_clone(data))) goto fail;
        if (
            !mlvm_k_put(r, "normalized", mlvm_k_bool(1))) goto fail;
    } else if (!strcmp(op, "build_cfg") || !strcmp(op, "split_blocks")) {
        if (data->kind != MLVM_K_ARRAY) data = mlvm_k_get(payload, "instructions");
        n = data && data->kind == MLVM_K_ARRAY ? data->as.array.len : 0;
        a = mlvm_k_new(MLVM_K_ARRAY); b = mlvm_k_new(MLVM_K_ARRAY);
        if (!a || !b) goto fail;
        for (i = 0; i < n; ++i) {
            mlvm_k_value *node = mlvm_k_new(MLVM_K_OBJECT);
            if (!node || !mlvm_k_put(node, "id", mlvm_k_integer((long long)i)) ||
                !mlvm_k_put(node, "data", mlvm_k_clone(data->as.array.items[i]))) {
                mlvm_k_free(node); goto fail;
            }
            if (!mlvm_k_push(a, node)) goto fail;
            if (i) {
                mlvm_k_value *edge = mlvm_k_new(MLVM_K_ARRAY);
                if (!edge || !mlvm_k_push(edge, mlvm_k_integer((long long)(i-1))) ||
                    !mlvm_k_push(edge, mlvm_k_integer((long long)i))) {
                    mlvm_k_free(edge); goto fail;
                }
                if (!mlvm_k_push(b, edge)) goto fail;
            }
        }
        if (!mlvm_k_object_set(r, "nodes", a)) goto fail;
        a = NULL;
        if (!mlvm_k_object_set(r, "edges", b)) goto fail;
        b = NULL;
    } else if (strstr(op, "fold") || strstr(op, "propagat")) {
        if (!mlvm_k_put(r, "data", mlvm_k_clone(data)) ||
            !mlvm_k_put(r, "changed", mlvm_k_bool(0)) ||
            !mlvm_k_put(r, "diagnostics", mlvm_k_new(MLVM_K_ARRAY))) goto fail;
    } else {
        if (!mlvm_k_put(r, "data", mlvm_k_clone(data)) ||
            !mlvm_k_put(r, "operation", mlvm_k_string(op)) ||
            !mlvm_k_put(r, "executed", mlvm_k_bool(0))) goto fail;
    }
    return r;
fail: mlvm_k_free(a); mlvm_k_free(b); mlvm_k_free(r); return NULL;
}

/* Exact names of generic structural operations. A similarly named compiler
   operation must supply its own executor. The CFG projection is linear. */
static inline int mlvm_k_has_structural_operation(const char *op) {
    return !strcmp(op, "validate") || !strcmp(op, "validate_input") ||
           !strcmp(op, "normalize") || !strcmp(op, "summarize") ||
           !strcmp(op, "build_cfg") || !strcmp(op, "split_blocks");
}

/* An executor may set *error to this constant to report missing semantics. */
#define MLVM_K_UNIMPLEMENTED "no implementation for advertised operation"

static inline mlvm_k_value *mlvm_k_structural(const char *op, const mlvm_k_value *payload,
                                             const char **error) {
    if (mlvm_k_has_structural_operation(op))
        return mlvm_k_default(op, payload);
    *error = MLVM_K_UNIMPLEMENTED;
    return NULL;
}

/* _extra.execute differs from the default only in its normalize result. */
static inline mlvm_k_value *mlvm_k_extra(const char *op, const mlvm_k_value *payload,
                                         const mlvm_k_value *options, void *context,
                                         const char **error) {
    mlvm_k_value *r;
    (void)options; (void)context;
    r = mlvm_k_structural(op, payload, error);
    if (r && !strcmp(op, "normalize")) {
        size_t i;
        for (i = 0; i < r->as.object.len; ++i)
            if (!strcmp(r->as.object.keys[i], "normalized")) {
                free(r->as.object.keys[i]);
                mlvm_k_free(r->as.object.values[i]);
                --r->as.object.len;
                memmove(r->as.object.keys + i, r->as.object.keys + i + 1,
                        (r->as.object.len - i) * sizeof(*r->as.object.keys));
                memmove(r->as.object.values + i, r->as.object.values + i + 1,
                        (r->as.object.len - i) * sizeof(*r->as.object.values));
                break;
            }
    }
    return r;
}

/* Returns NULL on invalid kernel/arguments or allocation failure. */
static inline mlvm_k_value *mlvm_kernel_run(const mlvm_kernel *k,
                                            const mlvm_k_value *payload,
                                            const mlvm_k_value *options) {
    mlvm_k_value *r = NULL, *ops = NULL, *ins = NULL, *outs = NULL;
    mlvm_k_value *p = NULL, *o = NULL, *result = NULL, *diags = NULL, *value = NULL;
    char *name = NULL, *category = NULL, *stage = NULL, *description = NULL;
    const mlvm_k_value *requested; const char *op, *error = NULL;
    size_t i; int supported = 0;
    if (!k || (payload && payload->kind != MLVM_K_OBJECT) ||
        (options && options->kind != MLVM_K_OBJECT) ||
        (k->metadata && k->metadata->kind != MLVM_K_OBJECT)) return NULL;
    name = mlvm_k_trim(k->name); category = mlvm_k_trim(k->category);
    stage = mlvm_k_trim(k->stage); description = mlvm_k_trim(k->description ? k->description : "");
    ops = mlvm_k_unique(k->operations, k->operation_count);
    ins = mlvm_k_unique(k->input_types, k->input_count);
    outs = mlvm_k_unique(k->output_types, k->output_count);
    if (!name || !*name || !category || !*category || !stage || !*stage ||
        !description || !ops || !ops->as.array.len || !ins || !outs) goto fail;
    p = payload ? mlvm_k_clone(payload) : mlvm_k_new(MLVM_K_OBJECT);
    o = options ? mlvm_k_clone(options) : mlvm_k_new(MLVM_K_OBJECT);
    r = mlvm_k_new(MLVM_K_OBJECT); result = mlvm_k_new(MLVM_K_OBJECT);
    diags = mlvm_k_new(MLVM_K_ARRAY);
    if (!p || !o || !r || !result || !diags) goto fail;
    requested = mlvm_k_get(o, "operation");
    /* C API accepts string or null operation; other JSON types are rejected. */
    if (requested && requested->kind != MLVM_K_NULL && requested->kind != MLVM_K_STRING) goto fail;
    op = requested && requested->kind == MLVM_K_STRING ? requested->as.string : ops->as.array.items[0]->as.string;
    for (i = 0; i < ops->as.array.len; ++i)
        if (!strcmp(op, ops->as.array.items[i]->as.string)) supported = 1;
    if (!supported) {
        mlvm_k_value *d = mlvm_k_new(MLVM_K_OBJECT);
        size_t len = strlen(name) + strlen(op) + 40; char *msg = (char *)malloc(len);
        if (!d || !msg) { mlvm_k_free(d); free(msg); goto fail; }
        /* Python repr quoting is approximated for operation names containing quotes. */
        { const char *part = " does not advertise operation '";
          strcpy(msg, name); strcat(msg, part); strcat(msg, op); strcat(msg, "'"); }
        if (!mlvm_k_put(d, "severity", mlvm_k_string("error")) ||
            !mlvm_k_put(d, "code", mlvm_k_string("unsupported-operation")) ||
            !mlvm_k_put(d, "message", mlvm_k_string(msg)) ||
            !mlvm_k_put(d, "available_operations", mlvm_k_clone(ops))) {
            free(msg); mlvm_k_free(d); goto fail;
        }
        free(msg);
        if (!mlvm_k_push(diags, d)) goto fail;
        value = mlvm_k_clone(p);
    } else {
        value = k->executor ? k->executor(op, p, o, k->context, &error)
                            : mlvm_k_structural(op, p, &error);
        if (!value && error) {
            mlvm_k_value *d = mlvm_k_new(MLVM_K_OBJECT);
            const char *code = strcmp(error, MLVM_K_UNIMPLEMENTED) ?
                "invalid-input" : "unimplemented-operation";
            if (!d || !mlvm_k_put(d, "severity", mlvm_k_string("error")) ||
                !mlvm_k_put(d, "code", mlvm_k_string(code)) ||
                !mlvm_k_put(d, "message", mlvm_k_string(error))) { mlvm_k_free(d); goto fail; }
            if (!mlvm_k_push(diags, d)) goto fail;
            value = mlvm_k_new(MLVM_K_OBJECT);
        }
    }
    if (!value) goto fail;
    if (!*description) {
        free(description); description = (char *)malloc(strlen(name) + 16);
        if (!description) goto fail;
        strcpy(description, name); strcat(description, " langsys kernel");
    }
    if (!mlvm_k_put(result, "status", mlvm_k_string(diags->as.array.len ? "error" : "ok")) ||
        !mlvm_k_put(result, "operation", mlvm_k_string(op))) goto fail;
    if (!mlvm_k_object_set(result, "value", value)) goto fail;
    value = NULL;
    if (!mlvm_k_object_set(result, "diagnostics", diags)) goto fail;
    diags = NULL;
    if (!mlvm_k_put(r, "kernel", mlvm_k_string(name)) ||
        !mlvm_k_put(r, "category", mlvm_k_string(category)) ||
        !mlvm_k_put(r, "stage", mlvm_k_string(stage)) ||
        !mlvm_k_put(r, "description", mlvm_k_string(description)) ||
        !mlvm_k_put(r, "metadata", k->metadata ? mlvm_k_clone(k->metadata) : mlvm_k_new(MLVM_K_OBJECT))) goto fail;
#define MLVM_K_MOVE(key, var) do { if (!mlvm_k_object_set(r, key, var)) goto fail; var = NULL; } while (0)
    MLVM_K_MOVE("operations", ops); MLVM_K_MOVE("input_types", ins);
    MLVM_K_MOVE("output_types", outs); MLVM_K_MOVE("payload", p);
    MLVM_K_MOVE("options", o); MLVM_K_MOVE("result", result);
#undef MLVM_K_MOVE
    free(name); free(category); free(stage); free(description); return r;
fail:
    free(name); free(category); free(stage); free(description);
    mlvm_k_free(ops); mlvm_k_free(ins); mlvm_k_free(outs); mlvm_k_free(p);
    mlvm_k_free(o); mlvm_k_free(result); mlvm_k_free(diags); mlvm_k_free(value); mlvm_k_free(r);
    return NULL;
}
#endif
