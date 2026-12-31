#ifndef MLVM_SUPPORT_CALL_GRAPH_H
#define MLVM_SUPPORT_CALL_GRAPH_H

#include "value_ops.h"

/* Graphs are {caller: [callee, ...]}. An IR module has functions with
 * name/blocks/instructions; direct calls have op="call", callee. Undeclared
 * callees are external leaves. Also accept already-extracted function.calls. */
static inline mlvm_k_value *mlvm_support_graph_build(const mlvm_k_value *module,
                                                    const char **error)
{
    const mlvm_k_value *functions = mlvm_k_get(module, "functions");
    mlvm_k_value *graph = NULL, *edges;
    size_t fi, bi, ii, ei;
    if (!mlvm_value_kind(functions, MLVM_K_ARRAY))
        return mlvm_value_error(error, "expected a module with a functions array");
    if (functions->as.array.len > 65536)
        return mlvm_value_error(error, "call graph vertex limit exceeded");
    graph = mlvm_k_new(MLVM_K_OBJECT);
    if (!graph) return NULL;
    for (fi = 0; fi < functions->as.array.len; ++fi) {
        const mlvm_k_value *function = functions->as.array.items[fi];
        const mlvm_k_value *calls = mlvm_k_get(function, "calls");
        const mlvm_k_value *blocks = mlvm_k_get(function, "blocks");
        const char *name = mlvm_value_name(mlvm_k_get(function, "name"));
        if (!name || mlvm_k_get(graph, name) ||
            (calls && !mlvm_value_kind(calls, MLVM_K_ARRAY)) ||
            (blocks && !mlvm_value_kind(blocks, MLVM_K_ARRAY))) goto invalid;
        edges = mlvm_k_new(MLVM_K_ARRAY);
        if (!mlvm_k_put(graph, name, edges)) goto fail;
        for (ii = 0; calls && ii < calls->as.array.len; ++ii) {
            const mlvm_k_value *callee = calls->as.array.items[ii];
            if (!mlvm_value_name(callee)) goto invalid;
            if (!mlvm_k_push(edges, mlvm_k_clone(callee))) goto fail;
        }
        for (bi = 0; blocks && bi < blocks->as.array.len; ++bi) {
            const mlvm_k_value *instructions = mlvm_k_get(blocks->as.array.items[bi], "instructions");
            if (!mlvm_value_kind(instructions, MLVM_K_ARRAY)) goto invalid;
            for (ii = 0; ii < instructions->as.array.len; ++ii) {
                const mlvm_k_value *instruction = instructions->as.array.items[ii];
                const char *op = mlvm_value_name(mlvm_k_get(instruction, "op"));
                const mlvm_k_value *callee = mlvm_k_get(instruction, "callee");
                if (!op) op = mlvm_value_name(mlvm_k_get(instruction, "opcode"));
                if (!op) goto invalid;
                if (!callee) callee = mlvm_k_get(instruction, "fn");
                if (strcmp(op, "call") || !callee) continue; /* indirect call */
                if (!mlvm_value_name(callee)) goto invalid;
                if (!mlvm_k_push(edges, mlvm_k_clone(callee))) goto fail;
            }
        }
    }
    for (fi = 0; fi < graph->as.object.len; ++fi) {
        edges = graph->as.object.values[fi];
        for (ei = 0; ei < edges->as.array.len; ++ei) {
            const char *callee = edges->as.array.items[ei]->as.string;
            if (!mlvm_k_get(graph, callee)) {
                if (graph->as.object.len == 65536) {
                    *error = "call graph vertex limit exceeded";
                    goto fail;
                }
                if (!mlvm_k_put(graph, callee, mlvm_k_new(MLVM_K_ARRAY))) goto fail;
            }
        }
    }
    return graph;
invalid:
    *error = "invalid function, duplicate name, block, or direct call";
fail:
    mlvm_k_free(graph);
    return NULL;
}

typedef struct {
    size_t index, low, next_edge;
    int stacked, self_edge;
} mlvm_support_graph_vertex;

/* Iterative Tarjan traversal. SCCs are reported in callee-first order;
 * topological_sort requires a DAG, while detect_recursion returns cyclic SCCs. */
static inline mlvm_k_value *mlvm_support_call_graph(const char *op,
    const mlvm_k_value *payload, const mlvm_k_value *options, void *ctx, const char **error)
{
    const mlvm_k_value *input = mlvm_value_input(payload);
    const mlvm_k_value *graph = mlvm_k_get(input, "graph"), *targets, *target;
    const mlvm_k_value *functions = mlvm_k_get(input, "functions");
    mlvm_k_value *owned_graph = NULL, *indices = NULL, *result = NULL, *component = NULL;
    mlvm_support_graph_vertex *vertices = NULL;
    size_t *dfs = NULL, *stack = NULL;
    size_t count, i, j, node, child, dfs_size = 0, stack_size = 0, next_index = 0;
    int topo = !strcmp(op, "topological_sort"), recursion = !strcmp(op, "detect_recursion");
    (void)options;
    (void)ctx;
    if (!strcmp(op, "build_from_ir")) return mlvm_support_graph_build(input, error);
    if (!mlvm_value_kind(graph, MLVM_K_OBJECT)) graph = NULL;
    if (!graph && mlvm_value_kind(functions, MLVM_K_ARRAY) &&
        ((functions->as.array.len && mlvm_value_kind(functions->as.array.items[0], MLVM_K_OBJECT)) ||
         mlvm_k_get(input, "globals") || mlvm_k_get(input, "declarations"))) {
        graph = owned_graph = mlvm_support_graph_build(input, error);
        if (!graph) return NULL;
    }
    if (!graph) graph = input;
    if (!mlvm_value_kind(graph, MLVM_K_OBJECT)) {
        *error = "expected a call-graph object";
        goto fail;
    }
    count = graph->as.object.len;
    if (count > 65536) {
        *error = "call graph vertex limit exceeded";
        goto fail;
    }
    vertices = (mlvm_support_graph_vertex *)calloc(count + 1, sizeof(*vertices));
    dfs = (size_t *)calloc(count + 1, sizeof(*dfs));
    stack = (size_t *)calloc(count + 1, sizeof(*stack));
    indices = mlvm_k_new(MLVM_K_OBJECT);
    result = mlvm_k_new(MLVM_K_ARRAY);
    if (!vertices || !dfs || !stack || !indices || !result) goto fail;
    for (i = 0; i < count; ++i) {
        if (!*graph->as.object.keys[i] || !mlvm_value_kind(graph->as.object.values[i], MLVM_K_ARRAY))
            goto invalid;
        if (!mlvm_k_put(indices, graph->as.object.keys[i], mlvm_k_integer((long long)i))) goto fail;
    }
    for (i = 0; i < count; ++i) {
        targets = graph->as.object.values[i];
        for (j = 0; j < targets->as.array.len; ++j)
            if (!mlvm_k_get(indices, mlvm_value_name(targets->as.array.items[j]))) goto invalid;
    }
    for (i = 0; i < count; ++i) {
        if (vertices[i].index) continue;
        dfs[dfs_size++] = i;
        while (dfs_size) {
            node = dfs[dfs_size - 1];
            mlvm_support_graph_vertex *vertex = &vertices[node];
            if (!vertex->index) {
                vertex->index = vertex->low = ++next_index;
                vertex->stacked = 1;
                stack[stack_size++] = node;
            }
            targets = graph->as.object.values[node];
            if (vertex->next_edge < targets->as.array.len) {
                target = targets->as.array.items[vertex->next_edge++];
                child = (size_t)mlvm_k_get(indices, target->as.string)->as.integer;
                if (child == node) vertex->self_edge = 1;
                if (!vertices[child].index) dfs[dfs_size++] = child;
                else if (vertices[child].stacked && vertices[child].index < vertex->low)
                    vertex->low = vertices[child].index;
                continue;
            }
            --dfs_size;
            if (dfs_size && vertex->low < vertices[dfs[dfs_size - 1]].low)
                vertices[dfs[dfs_size - 1]].low = vertex->low;
            if (vertex->low != vertex->index) continue;
            if (topo) {
                if (stack[stack_size - 1] != node || vertex->self_edge) {
                    *error = "call graph has a recursive cycle";
                    goto fail;
                }
                --stack_size;
                vertex->stacked = 0;
                if (!mlvm_k_push(result, mlvm_k_string(graph->as.object.keys[node]))) goto fail;
                continue;
            }
            if (recursion && stack[stack_size - 1] == node && !vertex->self_edge) {
                --stack_size;
                vertex->stacked = 0;
                continue;
            }
            component = mlvm_k_new(MLVM_K_ARRAY);
            do {
                child = stack[--stack_size];
                vertices[child].stacked = 0;
                if (!mlvm_k_push(component, mlvm_k_string(graph->as.object.keys[child]))) goto fail;
            } while (child != node);
            if (!mlvm_k_array_append(result, component)) goto fail;
            component = NULL;
        }
    }
    goto done;
invalid:
    *error = "invalid graph vertex or unknown callee";
fail:
    mlvm_k_free(result);
    result = NULL;
done:
    mlvm_k_free(component);
    mlvm_k_free(indices);
    mlvm_k_free(owned_graph);
    free(stack);
    free(dfs);
    free(vertices);
    return result;
}

#endif
