#ifndef MLVM_CONCURRENCY_CCS_MODEL_H
#define MLVM_CONCURRENCY_CCS_MODEL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MLVM_CCS_TAU, MLVM_CCS_INPUT, MLVM_CCS_OUTPUT } mlvm_ccs_action;
typedef enum { MLVM_CCS_OK, MLVM_CCS_INVALID, MLVM_CCS_BUFFER_TOO_SMALL } mlvm_ccs_status;

typedef struct {
    size_t from;
    size_t to;
    mlvm_ccs_action action;
    uint32_t label;
} mlvm_ccs_transition;

typedef struct {
    size_t state_count;
    size_t transition_count;
    const mlvm_ccs_transition *transitions;
} mlvm_ccs_process;

typedef struct {
    size_t left;
    size_t right;
    mlvm_ccs_action action;
    uint32_t label;
} mlvm_ccs_step;

/* Enumerate the outgoing transitions of a pair of finite labelled transition
 * systems. Left independent steps precede right independent steps; then come
 * synchronized pairs in left-major order. Complementary actions with equal
 * labels synchronize to tau. A nonzero restricted_label suppresses independent
 * occurrences of that label while allowing its synchronizations. Tau must have
 * label zero; visible labels must be nonzero. Duplicate edges are preserved.
 * On insufficient capacity, count is the required capacity and steps is
 * untouched. Use steps=NULL/capacity=0 to query. */
mlvm_ccs_status mlvm_ccs_enabled(const mlvm_ccs_process *left, size_t left_state,
    const mlvm_ccs_process *right, size_t right_state, uint32_t restricted_label,
    mlvm_ccs_step *steps, size_t capacity, size_t *count);

#ifdef __cplusplus
}
#endif
#endif
