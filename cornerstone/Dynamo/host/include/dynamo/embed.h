#ifndef DYNAMO_EMBED_H
#define DYNAMO_EMBED_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DYNAMO_EMBED_ABI_VERSION 1u
typedef struct dynamo_model_v1 dynamo_model_v1;
typedef int32_t dynamo_status_v1;
#define DYNAMO_OK_V1 0
#define DYNAMO_INVALID_ARGUMENT_V1 1
#define DYNAMO_INVALID_SOURCE_V1 2
#define DYNAMO_INVALID_PROGRAM_V1 3
#define DYNAMO_OUT_OF_RANGE_V1 4
#define DYNAMO_INTERNAL_ERROR_V1 5

/* All input strings are NUL-terminated and must remain valid for the call.
 * Error buffers are optional: pass NULL and zero, or writable storage and
 * its capacity. When provided, they are always NUL-terminated. */
typedef struct dynamo_facet_source_v1 {
    const char *kind;
    const char *path;
    const char *text;
} dynamo_facet_source_v1;

uint32_t dynamo_embed_abi_version_v1(void);

/* On failure *out is NULL. No scripts or facet callbacks are executed.
 * name/kind and the control source are required. facets may be NULL iff
 * facet_count is zero. Release the successful handle with model_destroy. */
dynamo_status_v1 dynamo_model_build_v1(
    const char *name, const char *kind, const char *control_path,
    const char *control_text, const dynamo_facet_source_v1 *facets,
    size_t facet_count, dynamo_model_v1 **out, char *error, size_t error_cap);
void dynamo_model_destroy_v1(dynamo_model_v1 *model);

/* Returned strings are borrowed, read-only and valid until model destruction.
 * Indices are enumeration positions, not stable operation identifiers. */
dynamo_status_v1 dynamo_model_name_v1(const dynamo_model_v1 *model, const char **out);
dynamo_status_v1 dynamo_model_operation_count_v1(const dynamo_model_v1 *model, size_t *out);
dynamo_status_v1 dynamo_model_operation_name_v1(const dynamo_model_v1 *model, size_t index,
                                                const char **out);

/* Parse and structurally verify the supported SSA subset. Nonzero diagnostic
 * count is DYNAMO_INVALID_PROGRAM_V1, not a proof failure. On error the first
 * diagnostic is copied to error. A successful result is not equivalence proof. */
dynamo_status_v1 dynamo_model_verify_ssa_v1(const dynamo_model_v1 *model,
    const char *json, size_t json_size, size_t *diagnostic_count,
    char *error, size_t error_cap);

#ifdef __cplusplus
}
#endif
#endif
