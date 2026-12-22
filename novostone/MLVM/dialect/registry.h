#ifndef MLVM_DIALECT_REGISTRY_H
#define MLVM_DIALECT_REGISTRY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mlvm_dialect_registry mlvm_dialect_registry;

typedef struct {
    const char *const *items;
    size_t count;
} mlvm_dialect_names;

typedef struct {
    const char *name; /* Fully qualified: namespace.operation. */
    mlvm_dialect_names operands;
    mlvm_dialect_names results;
    size_t regions;
    size_t successors;
    mlvm_dialect_names effects;
} mlvm_dialect_operation;

typedef struct {
    const char *namespace_name;
    const mlvm_dialect_operation *operations;
    size_t operation_count;
} mlvm_dialect_descriptor;

typedef struct {
    const char *name;
    mlvm_dialect_names operands;
    mlvm_dialect_names results;
    size_t regions;
    size_t successors;
} mlvm_dialect_instance;

typedef enum {
    MLVM_DIALECT_OK = 0,
    MLVM_DIALECT_INVALID = 1,
    MLVM_DIALECT_DUPLICATE = 2,
    MLVM_DIALECT_NOT_FOUND = 3,
    MLVM_DIALECT_MISMATCH = 4,
    MLVM_DIALECT_NO_MEMORY = 5
} mlvm_dialect_status;

/* A new registry is empty. NULL means allocation failure. */
mlvm_dialect_registry *mlvm_dialect_registry_create(void);
void mlvm_dialect_registry_free(mlvm_dialect_registry *registry);

/*
 * Registration adds a whole namespace atomically and deep-copies its schema.
 * A namespace is nonempty and contains no dot. Every operation must have its
 * namespace as a prefix followed by a dot and a nonempty suffix. Namespace
 * and operation names are case-sensitive and duplicates are rejected.
 * Strings are NUL-terminated; type and effect names must be nonempty.
 * Effects are explicit and unique; "pure" must be used alone. An array may
 * have a NULL pointer only when its count is zero.
 *
 * When supplied, diagnostic is set to NULL on success or to a static
 * message on failure. The caller does not free this message.
 */
mlvm_dialect_status mlvm_dialect_registry_register(
    mlvm_dialect_registry *registry, const mlvm_dialect_descriptor *descriptor,
    const char **diagnostic);

/*
 * Lookup returns a borrowed immutable descriptor or NULL. Views and all
 * their data remain valid across further registrations, until registry free.
 * Callers must synchronize access if a registry is mutated concurrently.
 */
const mlvm_dialect_descriptor *mlvm_dialect_registry_find_dialect(
    const mlvm_dialect_registry *registry, const char *namespace_name);
const mlvm_dialect_operation *mlvm_dialect_registry_find_operation(
    const mlvm_dialect_registry *registry, const char *qualified_name);

/*
 * Check exact operand/result names and counts, region count and successor
 * count. This is signature checking; it does not inspect IR bodies, SSA,
 * successor arguments or actual effects. Diagnostic follows register().
 */
mlvm_dialect_status mlvm_dialect_registry_verify(
    const mlvm_dialect_registry *registry, const mlvm_dialect_instance *instance,
    const char **diagnostic);

#ifdef __cplusplus
}
#endif

#endif
