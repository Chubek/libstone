#ifndef HENPECK_EMBEDDING_H
#define HENPECK_EMBEDDING_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define HENPECK_EMBEDDING_ABI 1u
/* Workspace owns all state. Not concurrently mutable. Borrowed strings
 * remain valid until the next mutation or workspace destruction.
 * Native theorem pointers are deliberately not exposed. */
typedef struct henpeck_workspace henpeck_workspace;
typedef enum henpeck_result {
    HENPECK_SUCCESS=0, HENPECK_FAILURE=1, HENPECK_INVALID_ARGUMENT=2
} henpeck_result;
typedef int (*henpeck_proof_sink)(void *ctx,
                                 const char *theory, size_t theory_bytes,
                                 const char *proof, size_t proof_bytes,
                                 int axiom_dependent);
uint32_t henpeck_embedding_version(void);
/* classical = 1 for HOL, 0 for IHOL. Axioms denied by default. */
henpeck_workspace *henpeck_workspace_create(int classical);
void henpeck_workspace_destroy(henpeck_workspace *workspace);
henpeck_result henpeck_workspace_load(henpeck_workspace *workspace,
                                     const char *source, size_t bytes);
const char *henpeck_workspace_error(const henpeck_workspace *workspace);
size_t henpeck_workspace_theorem_count(const henpeck_workspace *workspace);
const char *henpeck_workspace_theorem_name(const henpeck_workspace *workspace,
                                          size_t zero_based_index);
/* Sink buffers are borrowed for a single call, sink must copy to retain.
 * Sink returns 0 on success; no proof is returned when name is unknown. */
henpeck_result henpeck_workspace_export(henpeck_workspace *workspace,
                                       const char *name, henpeck_proof_sink sink,
                                       void *context);
#ifdef __cplusplus
}
#endif
#endif
