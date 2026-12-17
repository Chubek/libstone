#ifndef MLVM_POLYHEDRAL_POLYHEDRAL_H
#define MLVM_POLYHEDRAL_POLYHEDRAL_H

/*
 * Native ISL implementations of the relation-based langsys kernels.
 * Requires libisl. All arguments are borrowed; returned ISL objects are owned
 * by the caller. NULL results and isl_bool_error indicate ISL/input errors.
 * A NULL optional context, domain restriction, or transformation is omitted.
 */
#include <isl/union_map.h>
#include <isl/union_set.h>
#include <isl/space.h>
#include <isl/schedule.h>
#include <isl/schedule_node.h>
#include <isl/ast_build.h>

/* Flags correspond to the source SCoP report's reason strings. A NULL
 * accesses argument means missing, whereas an empty map is present. */
enum mlvm_polyhedral_scop_reason {
    MLVM_POLY_SCOP_EMPTY_DOMAIN = 1u,
    MLVM_POLY_SCOP_MISSING_ACCESSES = 2u,
    MLVM_POLY_SCOP_ACCESSES_OUTSIDE_DOMAIN = 4u,
    MLVM_POLY_SCOP_INCONSISTENT_CONTEXT = 8u
};

static inline isl_stat
mlvm_polyhedral_scop_reasons(isl_union_set *domain, isl_union_set *context,
                             isl_union_map *accesses, unsigned *reasons)
{
    unsigned result = 0;
    isl_bool empty;
    isl_union_set *s;
    if (!domain || !reasons) return isl_stat_error;
    empty = isl_union_set_is_empty(domain);
    if (empty < 0) return isl_stat_error;
    if (empty) result |= MLVM_POLY_SCOP_EMPTY_DOMAIN;
    if (!accesses) {
        result |= MLVM_POLY_SCOP_MISSING_ACCESSES;
    } else {
        s = isl_union_set_intersect(
            isl_union_map_domain(isl_union_map_copy(accesses)),
            isl_union_set_copy(domain));
        empty = isl_union_set_is_empty(s);
        isl_union_set_free(s);
        if (empty < 0) return isl_stat_error;
        if (empty) result |= MLVM_POLY_SCOP_ACCESSES_OUTSIDE_DOMAIN;
    }
    if (context) {
        s = isl_union_set_gist_params(isl_union_set_copy(domain),
                                      isl_union_set_params(isl_union_set_copy(context)));
        empty = isl_union_set_is_empty(s);
        isl_union_set_free(s);
        if (empty < 0) return isl_stat_error;
        if (empty) result |= MLVM_POLY_SCOP_INCONSISTENT_CONTEXT;
    }
    *reasons = result;
    return isl_stat_ok;
}

/* Visit bands in source preorder; depth counts all tree nodes. The node is
 * borrowed for the callback. Return isl_stat_error to stop traversal. The
 * band node exposes member coincidence, permutability and partial schedule. */
typedef isl_stat (*mlvm_polyhedral_band_fn)(isl_schedule_node *node,
                                            unsigned depth, void *user);

static inline isl_stat
mlvm_polyhedral_visit_bands_node(isl_schedule_node *node, unsigned depth,
                                 mlvm_polyhedral_band_fn callback, void *user)
{
    isl_size count;
    int i;
    enum isl_schedule_node_type type;
    if (!node) return isl_stat_error;
    type = isl_schedule_node_get_type(node);
    if (type == isl_schedule_node_error) return isl_stat_error;
    if (type == isl_schedule_node_band && callback(node, depth, user) < 0)
        return isl_stat_error;
    count = isl_schedule_node_n_children(node);
    if (count < 0) return isl_stat_error;
    for (i = 0; i < count; ++i) {
        isl_schedule_node *child = isl_schedule_node_child(isl_schedule_node_copy(node), i);
        isl_stat status = mlvm_polyhedral_visit_bands_node(child, depth + 1,
                                                            callback, user);
        isl_schedule_node_free(child);
        if (status < 0) return isl_stat_error;
    }
    return isl_stat_ok;
}

static inline isl_stat
mlvm_polyhedral_visit_bands(isl_schedule *schedule,
                            mlvm_polyhedral_band_fn callback, void *user)
{
    isl_schedule_node *root;
    isl_stat result;
    if (!schedule || !callback) return isl_stat_error;
    root = isl_schedule_get_root(schedule);
    result = mlvm_polyhedral_visit_bands_node(root, 0, callback, user);
    isl_schedule_node_free(root);
    return result;
}

static inline isl_union_set *
mlvm_polyhedral_domain(isl_union_set *domain, isl_union_set *context)
{
    isl_union_set *r;
    if (!domain) return NULL;
    r = isl_union_set_coalesce(isl_union_set_copy(domain));
    if (context)
        r = isl_union_set_coalesce(isl_union_set_gist_params(
            r, isl_union_set_params(isl_union_set_copy(context))));
    return r;
}

static inline isl_union_map *
mlvm_polyhedral_normalize_map(isl_union_map *map, isl_union_set *context)
{
    isl_union_map *r;
    if (!map) return NULL;
    r = isl_union_map_coalesce(isl_union_map_copy(map));
    if (context)
        r = isl_union_map_coalesce(isl_union_map_gist_params(
            r, isl_union_set_params(isl_union_set_copy(context))));
    return r;
}

static inline isl_union_map *
mlvm_polyhedral_restrict(isl_union_map *access, isl_union_set *domain)
{
    isl_union_map *r;
    if (!access) return NULL;
    r = isl_union_map_copy(access);
    if (domain)
        r = isl_union_map_intersect_domain(r, isl_union_set_copy(domain));
    return isl_union_map_coalesce(r);
}

/* Composition is relational, not ordered flow analysis: self edges remain. */
static inline isl_union_map *
mlvm_polyhedral_dependence(isl_union_map *source, isl_union_map *sink,
                           isl_union_set *domain)
{
    isl_union_map *a, *b;
    if (!source || !sink) return NULL;
    a = mlvm_polyhedral_restrict(source, domain);
    b = mlvm_polyhedral_restrict(sink, domain);
    return isl_union_map_coalesce(
        isl_union_map_apply_range(a, isl_union_map_reverse(b)));
}

/* Legal pairs are those with at least one lexicographically forward pair of
 * schedule images, matching ISL's lex_lt_union_map even for multivalued maps.
 * A dependence without a comparable scheduled image is a violation. */
static inline isl_union_map *
mlvm_polyhedral_violations(isl_union_map *schedule, isl_union_map *deps)
{
    isl_union_map *forward;
    if (!schedule || !deps) return NULL;
    forward = isl_union_map_lex_lt_union_map(isl_union_map_copy(schedule),
                                             isl_union_map_copy(schedule));
    return isl_union_map_coalesce(
        isl_union_map_subtract(isl_union_map_copy(deps), forward));
}

static inline isl_bool
mlvm_polyhedral_is_legal(isl_union_map *schedule, isl_union_map *deps)
{
    isl_union_map *v = mlvm_polyhedral_violations(schedule, deps);
    isl_bool result = v ? isl_union_map_is_empty(v) : isl_bool_error;
    isl_union_map_free(v);
    return result;
}

static inline isl_union_map *
mlvm_polyhedral_closure(isl_union_map *deps, isl_bool *exact)
{
    if (!deps || !exact) return NULL;
    return isl_union_map_coalesce(
        isl_union_map_transitive_closure(isl_union_map_copy(deps), exact));
}

/* Mirrors the source's closure ∩ reverse(dependences) test. */
static inline isl_bool
mlvm_polyhedral_has_cycles(isl_union_map *deps, isl_bool *exact)
{
    isl_union_map *closure, *cycles;
    isl_bool empty;
    if (!deps || !exact) return isl_bool_error;
    closure = mlvm_polyhedral_closure(deps, exact);
    if (!closure) return isl_bool_error;
    cycles = isl_union_map_intersect(closure,
                                    isl_union_map_reverse(isl_union_map_copy(deps)));
    if (!cycles) return isl_bool_error;
    empty = isl_union_map_is_empty(cycles);
    isl_union_map_free(cycles);
    if (empty == isl_bool_error) return isl_bool_error;
    return empty == isl_bool_true ? isl_bool_false : isl_bool_true;
}

/* Used for explicit tiling, transformations, and scattering. */
static inline isl_union_map *
mlvm_polyhedral_apply_range(isl_union_map *relation, isl_union_map *transform)
{
    if (!relation || !transform) return NULL;
    return isl_union_map_coalesce(isl_union_map_apply_range(
        isl_union_map_copy(relation), isl_union_map_copy(transform)));
}

static inline isl_union_set *
mlvm_polyhedral_footprint(isl_union_map *access, isl_union_set *domain)
{
    if (!access) return NULL;
    return isl_union_set_coalesce(
        isl_union_map_range(mlvm_polyhedral_restrict(access, domain)));
}

/* validity defaults to an empty relation; proximity defaults to validity. */
static inline isl_schedule *
mlvm_polyhedral_schedule(isl_union_set *domain, isl_union_map *validity,
                         isl_union_map *proximity)
{
    isl_union_map *v, *p;
    if (!domain) return NULL;
    v = validity ? isl_union_map_copy(validity) :
        isl_union_map_empty(isl_space_map_from_set(
            isl_union_set_get_space(domain)));
    p = proximity ? isl_union_map_copy(proximity) : isl_union_map_copy(v);
    return isl_union_set_compute_schedule(isl_union_set_copy(domain), v, p);
}

/* As in the Python kernel, retain iteration constraints in the AST input. */
static inline isl_ast_node *
mlvm_polyhedral_ast(isl_schedule *schedule, isl_union_set *domain,
                    isl_union_set *context)
{
    isl_ast_build *build;
    isl_ast_node *node;
    isl_union_map *map;
    isl_set *params;
    if (!schedule || !domain) return NULL;
    params = isl_union_set_params(isl_union_set_copy(context ? context : domain));
    build = isl_ast_build_from_context(params);
    map = isl_union_map_intersect_domain(isl_schedule_get_map(schedule),
                                         isl_union_set_copy(domain));
    node = isl_ast_build_node_from_schedule_map(build, map);
    isl_ast_build_free(build);
    return node;
}

#endif
