#ifndef MLVM_ANALYSIS_DATAFLOW_H
#define MLVM_ANALYSIS_DATAFLOW_H

/* A bounded powerset specialization of langsys analyzer/dataflow.py.
 * Node IDs are array indices; set members are bits 0..63.  The caller owns
 * the graph, node data and output arrays.  Edges are in insertion order. */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct { size_t src, dst; } mlvm_analysis_edge;
typedef struct { uint64_t defs, uses; } mlvm_analysis_block;
typedef uint64_t (*mlvm_analysis_transfer)(size_t node, uint64_t input,
                                           void *context);
typedef enum {
    MLVM_ANALYSIS_OK = 0, MLVM_ANALYSIS_INVALID,
    MLVM_ANALYSIS_NOMEM, MLVM_ANALYSIS_DIVERGED
} mlvm_analysis_status;

/* Matches the source's union-lattice worklist: all nodes initially queued,
 * boundary is overwritten when it has incoming (or outgoing) edges, and
 * output changes accumulate by union, even if a transfer removes bits.
 * A zero max_iterations means zero iterations, not an unlimited run.
 * Arrays must not overlap. On failure outputs may contain partial results. */
static inline mlvm_analysis_status
mlvm_analysis_solve_sets(size_t n, const mlvm_analysis_edge *edges,
                         size_t edge_count, size_t boundary, int forward,
                         uint64_t boundary_value, size_t max_iterations,
                         mlvm_analysis_transfer transfer, void *context,
                         uint64_t *in, uint64_t *out)
{
    size_t i, head = 0, count, iterations = 0;
    size_t *queue;
    unsigned char *queued;
    if (!n) return MLVM_ANALYSIS_OK;
    if (!transfer || !in || !out || boundary >= n || (edge_count && !edges) ||
        n > SIZE_MAX / sizeof(*queue)) return MLVM_ANALYSIS_INVALID;
    for (i = 0; i < edge_count; ++i)
        if (edges[i].src >= n || edges[i].dst >= n) return MLVM_ANALYSIS_INVALID;
    queue = (size_t *)malloc(n * sizeof(*queue));
    queued = (unsigned char *)malloc(n);
    if (!queue || !queued) { free(queue); free(queued); return MLVM_ANALYSIS_NOMEM; }
    for (i = 0; i < n; ++i) {
        in[i] = out[i] = 0;
        queue[i] = i;
        queued[i] = 1;
    }
    if (forward) in[boundary] = boundary_value;
    else out[boundary] = boundary_value;
    count = n;
    while (count) {
        size_t u, e;
        uint64_t value = 0, new_value, old;
        int has_neighbor = 0;
        if (iterations == max_iterations) {
            free(queue); free(queued); return MLVM_ANALYSIS_DIVERGED;
        }
        ++iterations;
        u = queue[head]; head = (head + 1) % n; --count; queued[u] = 0;
        for (e = 0; e < edge_count; ++e) {
            if ((forward ? edges[e].dst : edges[e].src) == u) {
                size_t v = forward ? edges[e].src : edges[e].dst;
                value |= forward ? out[v] : in[v];
                has_neighbor = 1;
            }
        }
        if (!has_neighbor) value = forward ? in[u] : out[u];
        if (forward) in[u] = value; else out[u] = value;
        old = forward ? out[u] : in[u];
        new_value = transfer(u, value, context);
        if ((new_value & ~old) != 0) {
            if (forward) out[u] = old | new_value; else in[u] = old | new_value;
            for (e = 0; e < edge_count; ++e) {
                if ((forward ? edges[e].src : edges[e].dst) == u) {
                    size_t v = forward ? edges[e].dst : edges[e].src;
                    if (!queued[v]) {
                        queue[(head + count) % n] = v; ++count; queued[v] = 1;
                    }
                }
            }
        }
    }
    free(queue); free(queued);
    return MLVM_ANALYSIS_OK;
}

static inline uint64_t
mlvm_analysis_liveness_transfer(size_t node, uint64_t out, void *context)
{
    const mlvm_analysis_block *blocks = (const mlvm_analysis_block *)context;
    return blocks[node].uses | (out & ~blocks[node].defs);
}

/* Each bit denotes one (variable, definition-site) pair.  For each node,
 * gen contains its definitions and kill contains all definition bits for
 * the variables it defines, including its own gen bits. */
typedef struct { uint64_t gen, kill; } mlvm_analysis_reaching_block;

static inline uint64_t
mlvm_analysis_reaching_transfer(size_t node, uint64_t in, void *context)
{
    const mlvm_analysis_reaching_block *blocks =
        (const mlvm_analysis_reaching_block *)context;
    return blocks[node].gen | (in & ~blocks[node].kill);
}

typedef enum {
    MLVM_ANALYSIS_FLAT_BOTTOM, MLVM_ANALYSIS_FLAT_VALUE, MLVM_ANALYSIS_FLAT_TOP
} mlvm_analysis_flat_kind;
typedef struct { mlvm_analysis_flat_kind kind; int64_t value; } mlvm_analysis_flat;

static inline mlvm_analysis_flat
mlvm_analysis_flat_join(mlvm_analysis_flat a, mlvm_analysis_flat b)
{
    if (a.kind == MLVM_ANALYSIS_FLAT_BOTTOM) return b;
    if (b.kind == MLVM_ANALYSIS_FLAT_BOTTOM) return a;
    if (a.kind == MLVM_ANALYSIS_FLAT_TOP || b.kind == MLVM_ANALYSIS_FLAT_TOP ||
        a.value != b.value) {
        mlvm_analysis_flat top = { MLVM_ANALYSIS_FLAT_TOP, 0 };
        return top;
    }
    return a;
}

static inline int
mlvm_analysis_flat_leq(mlvm_analysis_flat a, mlvm_analysis_flat b)
{
    return a.kind == MLVM_ANALYSIS_FLAT_BOTTOM ||
           b.kind == MLVM_ANALYSIS_FLAT_TOP ||
           (a.kind == b.kind && (a.kind != MLVM_ANALYSIS_FLAT_VALUE ||
                                  a.value == b.value));
}
#endif
