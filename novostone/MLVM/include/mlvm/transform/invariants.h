#ifndef MLVM_TRANSFORM_INVARIANTS_H
#define MLVM_TRANSFORM_INVARIANTS_H

/* The InvariantAnalyzer in transformer/licm.py, over a flattened loop body.
 * The caller supplies instructions in traversal order and scratch space of
 * count bytes. Strings and use arrays remain owned by the caller. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "mlvm/transform/policies.h"

typedef struct {
    const char *op;
    const char *dest;
    const char *const *uses; /* src1/src2/src/cond, args and phi values */
    size_t use_count;
} mlvm_transform_licm_instruction;

static inline int mlvm_transform_licm_is_const(const char *s)
{
    char *end;
    if (!s || !*s) return 0;
    if (*s == '#' || *s == '$' || !strncmp(s, "%c_", 3)) return 1;
    (void)strtod(s, &end);
    if (end == s) return 0;
    while (*end == ' ' || *end == '\t' || *end == '\n' ||
           *end == '\r' || *end == '\f' || *end == '\v') ++end;
    return !*end;
}

/* Returns the number of invariants, or SIZE_MAX on invalid input/insufficient
 * output capacity. output receives instruction indices in dependency order.
 * A definition with an unknown opcode can be invariant: as in the source,
 * invariance is separate from the later speculation/exit-dominance check. */
static inline size_t
mlvm_transform_licm_invariants(const mlvm_transform_licm_instruction *ins,
                               size_t count, unsigned char *scratch,
                               size_t *output, size_t capacity)
{
    size_t i, j, k, n = 0;
    int changed;
    if (count && (!ins || !scratch || !output || capacity < count))
        return (size_t)-1;
    if (count) memset(scratch, 0, count);
    do {
        changed = 0;
        for (i = 0; i < count; ++i) {
            const char *d = ins[i].dest;
            int ready = 1;
            if (!d || !*d || scratch[i] ||
                (ins[i].op && !strcmp(ins[i].op, "phi")) ||
                mlvm_transform_licm_has_side_effects(ins[i].op)) continue;
            /* The Python set tracks names rather than instruction identity. */
            for (j = 0; j < count; ++j)
                if (scratch[j] && ins[j].dest && !strcmp(d, ins[j].dest)) break;
            if (j != count) continue;
            if (ins[i].use_count && !ins[i].uses) return (size_t)-1;
            for (j = 0; j < ins[i].use_count && ready; ++j) {
                const char *u = ins[i].uses[j];
                int defined = 0, invariant = 0;
                if (!u || mlvm_transform_licm_is_const(u)) continue;
                for (k = 0; k < count; ++k)
                    if (ins[k].dest && *ins[k].dest && !strcmp(u, ins[k].dest)) {
                        defined = 1;
                        if (scratch[k]) invariant = 1;
                    }
                if (defined && !invariant) ready = 0;
            }
            if (ready) {
                scratch[i] = 1;
                output[n++] = i;
                changed = 1;
            }
        }
    } while (changed);
    return n;
}

#endif
