#include <assert.h>
#include <string.h>
#include "MLVM/optimization/operations.h"
#include "MLVM/transformer/policies.h"
#include "MLVM/transformer/invariants.h"
#include "MLVM/transformer/dominators.h"

int main(void)
{
    int input = 42;
    const mlvm_transform_kernel *k = mlvm_transform_find_kernel("langsys.optimization.constant_folding");
    mlvm_transform_result r;
    mlvm_transform_inline_size_policy p = mlvm_transform_inline_size_default();
    assert(k);
    r = mlvm_transform_run(k, NULL, &input);
    assert(r.kind == MLVM_TRANSFORM_UNIMPLEMENTED && r.data == &input);
    r = mlvm_transform_run(k, "propagate_literals", &input);
    assert(r.kind == MLVM_TRANSFORM_UNIMPLEMENTED);
    assert(mlvm_transform_run(k, "invented", &input).kind == MLVM_TRANSFORM_UNSUPPORTED);
    k = mlvm_transform_find_kernel("optimization.copy_propagation");
    assert(mlvm_transform_run(k, "collapse_moves", &input).kind == MLVM_TRANSFORM_UNIMPLEMENTED);
    assert(!mlvm_transform_find_kernel("unknown"));
    assert(mlvm_transform_licm_safe("add", NULL, 0));
    assert(!mlvm_transform_licm_safe("div", "#2", 0));
    assert(mlvm_transform_licm_safe("div", "#2", 1));
    assert(!mlvm_transform_licm_safe("div", "#0", 1));
    assert(!mlvm_transform_licm_safe("div", "#abc", 1));
    assert(mlvm_transform_licm_has_side_effects("store_i32"));
    assert(!mlvm_transform_licm_has_side_effects("load"));
    assert(mlvm_transform_inline_size_accept(&p, 0, 0, 1, 80));
    assert(!mlvm_transform_inline_size_accept(&p, 0, 0, 0, 41));
    assert(!mlvm_transform_inline_size_accept(&p, 5, 0, 1, 1));
    assert(!mlvm_transform_inline_size_accept(&p, 0, 1, 1, 1));
    p.spent = 8000;
    assert(!mlvm_transform_inline_size_accept(&p, 0, 0, 1, 1));
    assert(!mlvm_transform_inline_guard_accept(0, 4, 1, 0));
    {
        /* entry -> left/right -> join -> left; node 4 is unreachable. */
        unsigned char edges[25] = {0}, reach[5], dom[25];
        edges[0 * 5 + 1] = edges[0 * 5 + 2] = 1;
        edges[1 * 5 + 3] = edges[2 * 5 + 3] = 1;
        edges[3 * 5 + 1] = 1;
        assert(mlvm_transform_licm_dominators(edges, 5, 0, reach, dom));
        assert(dom[0 * 5 + 3] && !dom[1 * 5 + 3]);
        assert(dom[3 * 5 + 3] && !dom[3 * 5 + 1]);
        assert(!reach[4] && dom[4 * 5 + 4] && !dom[0 * 5 + 4]);
        assert(!mlvm_transform_licm_dominators(edges, 5, 5, reach, dom));
    }
    {
        const char *buses[] = {"a", "#2"};
        const char *auses[] = {"parameter", "2.5"};
        const char *cycle[] = {"cycle"};
        const char *phiuse[] = {"induction"};
        mlvm_transform_licm_instruction ins[] = {
            {"mul", "b", buses, 2}, {"add", "a", auses, 2},
            {"phi", "induction", NULL, 0}, {"add", "dependent", phiuse, 1},
            {"add", "cycle", cycle, 1}, {"store_i32", "effect", NULL, 0},
            {"load", "loaded", NULL, 0}
        };
        size_t out[7], n;
        unsigned char scratch[7];
        n = mlvm_transform_licm_invariants(ins, 7, scratch, out, 7);
        assert(n == 3 && out[0] == 1 && out[1] == 6 && out[2] == 0);
        assert(mlvm_transform_licm_invariants(ins, 7, scratch, out, 6) == (size_t)-1);
        assert(mlvm_transform_licm_invariants(NULL, 0, NULL, NULL, 0) == 0);
        assert(mlvm_transform_licm_is_const("%c_foo"));
        assert(!mlvm_transform_licm_is_const("12x"));
    }
    return 0;
}
