#include "ccs-model.h"

static int valid_process(const mlvm_ccs_process *process, size_t state)
{
    size_t i;
    if (!process || state >= process->state_count ||
        (process->transition_count && !process->transitions)) return 0;
    for (i = 0; i < process->transition_count; ++i) {
        const mlvm_ccs_transition *entry = &process->transitions[i];
        if (entry->from >= process->state_count || entry->to >= process->state_count)
            return 0;
        if (entry->action == MLVM_CCS_TAU) {
            if (entry->label) return 0;
        } else if ((entry->action != MLVM_CCS_INPUT && entry->action != MLVM_CCS_OUTPUT) ||
                   !entry->label) return 0;
    }
    return 1;
}

static int record(mlvm_ccs_step *steps, size_t *count, size_t left, size_t right,
                  mlvm_ccs_action action, uint32_t label)
{
    if (*count == SIZE_MAX) return 0;
    if (steps) steps[*count] = (mlvm_ccs_step){ left, right, action, label };
    ++*count;
    return 1;
}

static int enumerate(const mlvm_ccs_process *left, size_t left_state,
                     const mlvm_ccs_process *right, size_t right_state, uint32_t restriction,
                     mlvm_ccs_step *steps, size_t *length)
{
    size_t i, j;
    *length = 0;
    for (i = 0; i < left->transition_count; ++i) {
        const mlvm_ccs_transition *edge = &left->transitions[i];
        if (edge->from == left_state && (!restriction || edge->label != restriction) &&
            !record(steps, length, edge->to, right_state, edge->action, edge->label)) return 0;
    }
    for (j = 0; j < right->transition_count; ++j) {
        const mlvm_ccs_transition *edge = &right->transitions[j];
        if (edge->from == right_state && (!restriction || edge->label != restriction) &&
            !record(steps, length, left_state, edge->to, edge->action, edge->label)) return 0;
    }
    for (i = 0; i < left->transition_count; ++i) {
        const mlvm_ccs_transition *a = &left->transitions[i];
        if (a->from != left_state || a->action == MLVM_CCS_TAU) continue;
        for (j = 0; j < right->transition_count; ++j) {
            const mlvm_ccs_transition *b = &right->transitions[j];
            if (b->from == right_state && b->label == a->label && b->action != a->action &&
                !record(steps, length, a->to, b->to, MLVM_CCS_TAU, 0)) return 0;
        }
    }
    return 1;
}

mlvm_ccs_status mlvm_ccs_enabled(const mlvm_ccs_process *left, size_t left_state,
    const mlvm_ccs_process *right, size_t right_state, uint32_t restricted_label,
    mlvm_ccs_step *steps, size_t capacity, size_t *count)
{
    size_t required;
    if (!count || (!steps && capacity) || !valid_process(left, left_state) ||
        !valid_process(right, right_state) ||
        !enumerate(left, left_state, right, right_state, restricted_label, NULL, &required))
        return MLVM_CCS_INVALID;
    *count = required;
    if (capacity < required) return MLVM_CCS_BUFFER_TOO_SMALL;
    if (required)
        enumerate(left, left_state, right, right_state, restricted_label, steps, &required);
    return MLVM_CCS_OK;
}
