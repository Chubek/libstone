#include <assert.h>
#include <stdint.h>
#include "mlvm/analysis/dataflow.h"

static uint64_t identity(size_t node, uint64_t value, void *ctx)
{
    (void)node; (void)ctx; return value;
}

int main(void)
{
    const mlvm_analysis_edge edges[] = {{0,1},{1,2},{2,1},{2,3}};
    mlvm_analysis_block blocks[] = {{1,0},{2,1},{0,2},{0,4}};
    uint64_t in[4], out[4];
    mlvm_analysis_flat bot = {MLVM_ANALYSIS_FLAT_BOTTOM, 0};
    mlvm_analysis_flat a = {MLVM_ANALYSIS_FLAT_VALUE, 42};
    mlvm_analysis_flat b = {MLVM_ANALYSIS_FLAT_VALUE, 43};
    /* Two sites define x (bits 0 and 1); a third defines y (bit 2). */
    const mlvm_analysis_edge diamond[] = {{0,1},{0,2},{1,3},{2,3}};
    mlvm_analysis_reaching_block reaching[] = {
        {1,3}, {2,3}, {4,4}, {0,0}
    };
    assert(mlvm_analysis_solve_sets(4, edges, 4, 3, 0, 0, 100,
           mlvm_analysis_liveness_transfer, blocks, in, out) == MLVM_ANALYSIS_OK);
    assert(in[0] == 4 && in[1] == 5 && in[2] == 7 && in[3] == 4);
    assert(out[0] == 5 && out[1] == 7 && out[2] == 5 && out[3] == 0);
    assert(mlvm_analysis_solve_sets(4, edges, 4, 0, 1, 8, 100,
           identity, NULL, in, out) == MLVM_ANALYSIS_OK);
    assert(out[3] == 8);
    assert(mlvm_analysis_solve_sets(4, edges, 4, 0, 1, 8, 0,
           identity, NULL, in, out) == MLVM_ANALYSIS_DIVERGED);
    assert(mlvm_analysis_flat_join(bot, a).value == 42);
    assert(mlvm_analysis_flat_join(a, b).kind == MLVM_ANALYSIS_FLAT_TOP);
    assert(mlvm_analysis_flat_leq(bot, a));
    assert(!mlvm_analysis_flat_leq(a, b));
    assert(mlvm_analysis_solve_sets(4, diamond, 4, 0, 1, 0, 100,
           mlvm_analysis_reaching_transfer, reaching, in, out) == MLVM_ANALYSIS_OK);
    assert(out[1] == 2 && out[2] == 5 && in[3] == 7 && out[3] == 7);
    return 0;
}
