#ifndef MLVM_ANALYSIS_ALIAS_H
#define MLVM_ANALYSIS_ALIAS_H

/* PointsToResult query semantics, using caller-assigned location bits.
 * unknown is the bit assigned to UnknownLoc.INSTANCE (or zero if absent).
 * same_variable represents Python's equality of the two variable names. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Variables and abstract locations have independent, caller-assigned indices.
 * The location contents are synthetic proxy variables, as in alias.py.
 * At most 64 locations are supported; variables need not fit in 64 bits. */
typedef enum {
    MLVM_ALIAS_ADDRESS, MLVM_ALIAS_COPY, MLVM_ALIAS_LOAD, MLVM_ALIAS_STORE
} mlvm_alias_constraint_kind;

typedef struct {
    mlvm_alias_constraint_kind kind;
    /* ADDRESS: a = &location b; COPY: a = b; LOAD: a = *b;
     * STORE: *a = b. */
    size_t a, b;
} mlvm_alias_constraint;

typedef enum {
    MLVM_ALIAS_OK, MLVM_ALIAS_INVALID, MLVM_ALIAS_DIVERGED
} mlvm_alias_status;

/* Computes the least fixed point by repeated constraint scans. max_passes
 * includes the final unchanged scan; zero permits only an empty constraint
 * list. Outputs are reset on valid input and may be partial on divergence.
 * vars and locations must be disjoint, writable arrays. */
static inline mlvm_alias_status
mlvm_alias_solve(size_t variable_count, size_t location_count,
                 const mlvm_alias_constraint *constraints, size_t count,
                 size_t max_passes, uint64_t *vars, uint64_t *locations)
{
    size_t i, pass;
    if (location_count > 64 || (variable_count && !vars) ||
        (location_count && !locations) || (count && !constraints) ||
        variable_count > SIZE_MAX / sizeof(*vars))
        return MLVM_ALIAS_INVALID;
    for (i = 0; i < count; ++i) {
        const mlvm_alias_constraint *c = &constraints[i];
        if (c->kind < MLVM_ALIAS_ADDRESS || c->kind > MLVM_ALIAS_STORE ||
            c->a >= variable_count ||
            c->b >= (c->kind == MLVM_ALIAS_ADDRESS ? location_count : variable_count))
            return MLVM_ALIAS_INVALID;
    }
    if (variable_count) memset(vars, 0, variable_count * sizeof(*vars));
    if (location_count) memset(locations, 0, location_count * sizeof(*locations));
    if (!count) return MLVM_ALIAS_OK;
    for (pass = 0; pass < max_passes; ++pass) {
        int changed = 0;
        for (i = 0; i < count; ++i) {
            const mlvm_alias_constraint *c = &constraints[i];
            uint64_t old, mask;
            size_t loc;
            switch (c->kind) {
            case MLVM_ALIAS_ADDRESS:
                old = vars[c->a];
                vars[c->a] |= UINT64_C(1) << c->b;
                changed |= old != vars[c->a];
                break;
            case MLVM_ALIAS_COPY:
                old = vars[c->a];
                vars[c->a] |= vars[c->b];
                changed |= old != vars[c->a];
                break;
            case MLVM_ALIAS_LOAD:
                mask = vars[c->b];
                old = vars[c->a];
                for (loc = 0; loc < location_count; ++loc)
                    if (mask & (UINT64_C(1) << loc)) vars[c->a] |= locations[loc];
                changed |= old != vars[c->a];
                break;
            case MLVM_ALIAS_STORE:
                mask = vars[c->a];
                for (loc = 0; loc < location_count; ++loc) {
                    if (mask & (UINT64_C(1) << loc)) {
                        old = locations[loc];
                        locations[loc] |= vars[c->b];
                        changed |= old != locations[loc];
                    }
                }
                break;
            }
        }
        if (!changed) return MLVM_ALIAS_OK;
    }
    return MLVM_ALIAS_DIVERGED;
}

static inline int
mlvm_analysis_may_alias(uint64_t a, uint64_t b, uint64_t unknown,
                        int same_variable)
{
    if (same_variable) return 1;
    if (!a || !b) return 0;
    if ((a | b) & unknown) return 1;
    return (a & b) != 0;
}

static inline int
mlvm_analysis_must_alias(uint64_t a, uint64_t b, uint64_t unknown,
                         int same_variable)
{
    if (same_variable) return 1;
    return a && a == b && !(a & (a - 1)) && !(a & unknown);
}
#endif
