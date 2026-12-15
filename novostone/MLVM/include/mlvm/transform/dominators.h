#ifndef MLVM_TRANSFORM_DOMINATORS_H
#define MLVM_TRANSFORM_DOMINATORS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Dense directed CFG: edges[from * count + to] is nonzero for an edge.
 * The caller supplies count bytes for reachable and count*count bytes for
 * dominates. dominates[a * count + b] answers whether a dominates b.
 * Unreachable nodes retain only self-dominance, matching DominatorTree's
 * dominates(a,a); invalid inputs return 0. No heap allocation is used. */
static inline int
mlvm_transform_licm_dominators(const unsigned char *edges, size_t count,
                               size_t entry, unsigned char *reachable,
                               unsigned char *dominates)
{
    size_t i, j, p;
    int changed;
    if (!count || entry >= count || !edges || !reachable || !dominates ||
        count > SIZE_MAX / count) return 0;
    memset(reachable, 0, count);
    reachable[entry] = 1;
    do {
        changed = 0;
        for (i = 0; i < count; ++i)
            if (reachable[i])
                for (j = 0; j < count; ++j)
                    if (edges[i * count + j] && !reachable[j]) {
                        reachable[j] = 1;
                        changed = 1;
                    }
    } while (changed);
    for (i = 0; i < count; ++i)
        for (j = 0; j < count; ++j)
            dominates[i * count + j] = (unsigned char)
                (i == j || (j != entry && reachable[j] && reachable[i]));
    do {
        changed = 0;
        for (j = 0; j < count; ++j) {
            if (j == entry || !reachable[j]) continue;
            for (i = 0; i < count; ++i) {
                int value = i == j;
                if (!value) {
                    value = 1;
                    for (p = 0; p < count; ++p)
                        if (reachable[p] && edges[p * count + j] &&
                            !dominates[i * count + p]) {
                            value = 0;
                            break;
                        }
                }
                if (dominates[i * count + j] != value) {
                    dominates[i * count + j] = (unsigned char)value;
                    changed = 1;
                }
            }
        }
    } while (changed);
    return 1;
}

#endif
