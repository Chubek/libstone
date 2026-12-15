#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <isl/ast.h>
#include "mlvm/polyhedral/polyhedral.h"

static isl_stat count_band(isl_schedule_node *node, unsigned depth, void *user)
{
    unsigned *count = (unsigned *)user;
    isl_size members = isl_schedule_node_band_n_member(node);
    int i;
    assert(depth > 0 && members > 0);
    assert(isl_schedule_node_band_get_permutable(node) >= 0);
    for (i = 0; i < members; ++i)
        assert(isl_schedule_node_band_member_get_coincident(node, i) >= 0);
    ++*count;
    return isl_stat_ok;
}

static isl_stat stop_band(isl_schedule_node *node, unsigned depth, void *user)
{
    (void)node; (void)depth; (void)user;
    return isl_stat_error;
}

static void map_equal(isl_ctx *ctx, isl_union_map *actual, const char *expected)
{
    isl_union_map *e = isl_union_map_read_from_str(ctx, expected);
    assert(actual && e && isl_union_map_is_equal(actual, e) == isl_bool_true);
    isl_union_map_free(actual);
    isl_union_map_free(e);
}

static void set_equal(isl_ctx *ctx, isl_union_set *actual, const char *expected)
{
    isl_union_set *e = isl_union_set_read_from_str(ctx, expected);
    assert(actual && e && isl_union_set_is_equal(actual, e) == isl_bool_true);
    isl_union_set_free(actual);
    isl_union_set_free(e);
}

int main(void)
{
    isl_ctx *ctx = isl_ctx_alloc();
    isl_union_set *domain = isl_union_set_read_from_str(ctx,
        "{ S[i] : 0 <= i < 4 }");
    isl_union_map *writes = isl_union_map_read_from_str(ctx, "{ S[i] -> A[i] }");
    isl_union_map *reads = isl_union_map_read_from_str(ctx, "{ S[i] -> A[i-1] }");
    isl_union_map *schedule = isl_union_map_read_from_str(ctx, "{ S[i] -> [i] }");
    isl_union_map *deps = mlvm_polyhedral_dependence(writes, reads, domain);
    isl_union_map *tiles = isl_union_map_read_from_str(ctx,
        "{ [i] -> [q, r] : i = 2q + r and 0 <= r < 2 }");
    isl_union_map *cycle = isl_union_map_read_from_str(ctx,
        "{ S[0] -> S[1]; S[1] -> S[0] }");
    isl_union_map *loop = isl_union_map_read_from_str(ctx, "{ S[2] -> S[2] }");
    isl_schedule *computed;
    isl_ast_node *ast;
    isl_bool exact;
    unsigned reasons, bands = 0;
    isl_union_set *empty = isl_union_set_read_from_str(ctx, "{ S[i] : false }");
    isl_union_map *empty_access = isl_union_map_read_from_str(ctx, "{ }");

    map_equal(ctx, isl_union_map_copy(deps),
              "{ S[i] -> S[i+1] : 0 <= i <= 2 }");
    map_equal(ctx, mlvm_polyhedral_dependence(writes, writes, domain),
              "{ S[i] -> S[i] : 0 <= i < 4 }");
    set_equal(ctx, mlvm_polyhedral_footprint(reads, domain),
              "{ A[i] : -1 <= i <= 2 }");
    assert(mlvm_polyhedral_is_legal(schedule, deps) == isl_bool_true);
    assert(mlvm_polyhedral_is_legal(schedule, loop) == isl_bool_false);
    assert(mlvm_polyhedral_has_cycles(cycle, &exact) == isl_bool_true);
    assert(exact == isl_bool_true);
    assert(mlvm_polyhedral_has_cycles(deps, &exact) == isl_bool_false);
    map_equal(ctx, mlvm_polyhedral_apply_range(schedule, tiles),
              "{ S[i] -> [q,r] : i = 2q+r and 0 <= r < 2 }");
    computed = mlvm_polyhedral_schedule(domain, deps, NULL);
    assert(computed);
    assert(mlvm_polyhedral_visit_bands(computed, count_band, &bands) == isl_stat_ok);
    assert(bands > 0);
    assert(mlvm_polyhedral_visit_bands(computed, stop_band, NULL) == isl_stat_error);
    assert(mlvm_polyhedral_scop_reasons(domain, NULL, writes, &reasons) == isl_stat_ok);
    assert(reasons == 0);
    assert(mlvm_polyhedral_scop_reasons(empty, NULL, NULL, &reasons) == isl_stat_ok);
    assert(reasons == (MLVM_POLY_SCOP_EMPTY_DOMAIN | MLVM_POLY_SCOP_MISSING_ACCESSES));
    assert(mlvm_polyhedral_scop_reasons(domain, NULL, empty_access, &reasons) == isl_stat_ok);
    assert(reasons == MLVM_POLY_SCOP_ACCESSES_OUTSIDE_DOMAIN);
    assert(mlvm_polyhedral_scop_reasons(empty, empty, writes, &reasons) == isl_stat_ok);
    assert(reasons == (MLVM_POLY_SCOP_EMPTY_DOMAIN |
                       MLVM_POLY_SCOP_ACCESSES_OUTSIDE_DOMAIN |
                       MLVM_POLY_SCOP_INCONSISTENT_CONTEXT));
    ast = mlvm_polyhedral_ast(computed, domain, NULL);
    assert(ast);
    isl_ast_node_free(ast);
    isl_schedule_free(computed);
    assert(mlvm_polyhedral_is_legal(NULL, deps) == isl_bool_error);
    isl_union_map_free(empty_access);
    isl_union_set_free(empty);
    isl_union_map_free(loop);
    isl_union_map_free(cycle);
    isl_union_map_free(tiles);
    isl_union_map_free(deps);
    isl_union_map_free(schedule);
    isl_union_map_free(reads);
    isl_union_map_free(writes);
    isl_union_set_free(domain);
    isl_ctx_free(ctx);
    return 0;
}
