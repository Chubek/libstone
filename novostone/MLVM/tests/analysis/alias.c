#include <assert.h>
#include "mlvm/analysis/alias.h"

int main(void)
{
    const uint64_t unknown = 8;
    /* Deliberately reverse dependency order: propagation requires rescanning
     * both newly discovered pointers and populated location proxies. */
    const mlvm_alias_constraint cs[] = {
        {MLVM_ALIAS_LOAD, 4, 3}, {MLVM_ALIAS_COPY, 3, 0},
        {MLVM_ALIAS_STORE, 0, 2}, {MLVM_ALIAS_COPY, 2, 1},
        {MLVM_ALIAS_ADDRESS, 1, 63}, {MLVM_ALIAS_ADDRESS, 0, 0},
        {MLVM_ALIAS_COPY, 1, 4}
    };
    uint64_t vars[5], locs[64];
    mlvm_alias_constraint invalid = {MLVM_ALIAS_ADDRESS, 0, 64};
    assert(mlvm_analysis_may_alias(0, 0, unknown, 1));
    assert(mlvm_analysis_must_alias(0, 0, unknown, 1));
    assert(!mlvm_analysis_may_alias(unknown, 0, unknown, 0));
    assert(mlvm_analysis_may_alias(unknown, 1, unknown, 0));
    assert(!mlvm_analysis_must_alias(unknown, unknown, unknown, 0));
    assert(mlvm_analysis_must_alias(2, 2, unknown, 0));
    assert(!mlvm_analysis_must_alias(3, 3, unknown, 0));
    assert(!mlvm_analysis_may_alias(1, 2, unknown, 0));
    assert(mlvm_alias_solve(5, 64, cs, 7, 30, vars, locs) == MLVM_ALIAS_OK);
    assert(vars[0] == 1 && vars[3] == 1);
    assert(vars[1] == (UINT64_C(1) << 63));
    assert(vars[2] == vars[1] && vars[4] == vars[1]);
    assert(locs[0] == vars[1] && locs[63] == 0);
    assert(mlvm_alias_solve(5, 64, cs, 7, 1, vars, locs) == MLVM_ALIAS_DIVERGED);
    assert(mlvm_alias_solve(5, 64, &invalid, 1, 30, vars, locs) == MLVM_ALIAS_INVALID);
    assert(mlvm_alias_solve(0, 0, NULL, 0, 0, NULL, NULL) == MLVM_ALIAS_OK);
    return 0;
}
