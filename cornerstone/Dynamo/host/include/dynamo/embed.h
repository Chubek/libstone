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

#define DYNAMO_EMBED_ABI_VERSION_V2 2u
typedef struct dynamo_model_v2 dynamo_model_v2;
typedef struct dynamo_artifact_v2 dynamo_artifact_v2;
typedef int32_t dynamo_status_v2;
#define DYNAMO_OK_V2 0
#define DYNAMO_INVALID_ARGUMENT_V2 1
#define DYNAMO_INVALID_SOURCE_V2 2
#define DYNAMO_UNSUPPORTED_V2 3
#define DYNAMO_BUDGET_EXHAUSTED_V2 4
#define DYNAMO_REPLAY_REFUSED_V2 5
#define DYNAMO_INTERNAL_ERROR_V2 6

#define DYNAMO_ARTIFACT_MODEL_JSON_V2 1u
#define DYNAMO_ARTIFACT_C11_V2 2u
#define DYNAMO_ARTIFACT_REFERENCE_V2 3u

uint32_t dynamo_embed_abi_version_v2(void);

/* All calls are synchronous, deterministic and in-memory. Handles are immutable
 * and may be shared across readers; callers synchronize final destruction.
 * The v1 optional error-buffer convention applies. Owning outputs are NULL
 * on failure except for a replay refusal report, as documented below. */
dynamo_status_v2 dynamo_model_load_v2(const char *json, size_t size,
    dynamo_model_v2 **out, char *error, size_t error_cap);
void dynamo_model_destroy_v2(dynamo_model_v2 *model);
dynamo_status_v2 dynamo_model_artifact_v2(const dynamo_model_v2 *model, uint32_t kind,
    dynamo_artifact_v2 **out, char *error, size_t error_cap);

/* Execute one pure, total scalar operation. Inputs are ordered bit patterns,
 * converted to declared widths. The nonzero step cap is at most 100000.
 * The output value is written only on success. */
dynamo_status_v2 dynamo_model_execute_v2(const dynamo_model_v2 *model,
    const char *operation, const uint64_t *args, size_t count, size_t max_steps,
    uint64_t *out, char *error, size_t error_cap);

/* Replay an offline bundle without trusting recorded assumptions. OK means
 * replay completed: inspect the report for individual verdicts and proof
 * coverage. REPLAY_REFUSED returns a diagnostic report for an invalid bundle. */
dynamo_status_v2 dynamo_bundle_replay_v2(const char *json, size_t size,
    dynamo_artifact_v2 **out, char *error, size_t error_cap);

/* Borrowed immutable bytes, valid until artifact destruction; the artifact
 * is independent of the model. Size does not include the trailing NUL. */
dynamo_status_v2 dynamo_artifact_data_v2(const dynamo_artifact_v2 *artifact,
    const char **data, size_t *size);
void dynamo_artifact_destroy_v2(dynamo_artifact_v2 *artifact);

#ifdef __cplusplus
}
#endif
#endif
