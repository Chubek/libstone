#include "../ir/compiler_detail.hpp"
#include "polyhedral.h"

#include <isl/options.h>
#include <isl/version.h>

namespace mlvm::ilkern::detail {
namespace {

template<auto Free>
struct IslDelete {
    template<class T>
    void operator()(T *value) const noexcept { Free(value); }
};

using Set = std::unique_ptr<isl_union_set, IslDelete<isl_union_set_free>>;
using ParameterSet = std::unique_ptr<isl_set, IslDelete<isl_set_free>>;
using Map = std::unique_ptr<isl_union_map, IslDelete<isl_union_map_free>>;
using Schedule = std::unique_ptr<isl_schedule, IslDelete<isl_schedule_free>>;

template<class T>
T *require(T *value, const char *message)
{
    if (!value)
        throw std::invalid_argument(message);
    return value;
}

bool checked_bool(isl_bool value)
{
    if (value == isl_bool_error)
        throw std::invalid_argument("could not evaluate ISL predicate");
    return value == isl_bool_true;
}

Value isl_string(char *text)
{
    std::unique_ptr<char, IslDelete<std::free>> value(require(text, "could not serialize ISL result"));
    return string(value.get());
}

const mlvm_k_value *argument(const mlvm_k_value *payload, const char *key)
{
    const auto *direct = get(payload, key);
    return direct ? direct : get(data(payload), key);
}

bool absent(const mlvm_k_value *value)
{
    return !value || value->kind == MLVM_K_NULL ||
           (value->kind == MLVM_K_STRING && text(value).empty());
}

Set read_set(isl_ctx *ctx, const mlvm_k_value *value, std::string_view key)
{
    Set set(value && value->kind == MLVM_K_STRING ? isl_union_set_read_from_str(ctx, value->as.string)
                                                   : nullptr);
    if (!set)
        throw std::invalid_argument(std::string(key) + " must be an ISL union-set string");
    return set;
}

Set parse_set(isl_ctx *ctx, const mlvm_k_value *payload, const char *key, bool optional = false)
{
    const auto *value = argument(payload, key);
    return optional && absent(value) ? Set{} : read_set(ctx, value, key);
}

Map parse_map(isl_ctx *ctx, const mlvm_k_value *value, const char *key)
{
    Map map(value && value->kind == MLVM_K_STRING ? isl_union_map_read_from_str(ctx, value->as.string)
                                                  : nullptr);
    if (!map)
        throw std::invalid_argument(std::string(key) + " must be an ISL union-map string");
    return map;
}

Map unite(Map left, Map right)
{
    if (!left)
        return right;
    if (!right)
        return left;
    return Map(require(isl_union_map_union(left.release(), right.release()), "cannot join ISL maps"));
}

Map parse_maps(isl_ctx *ctx, const mlvm_k_value *payload, const char *key)
{
    const auto *value = argument(payload, key);
    if (value && value->kind != MLVM_K_ARRAY && value->kind != MLVM_K_STRING)
        throw std::invalid_argument(std::string(key) + " must be an ISL map string or list");
    Map result;
    for (const auto *item : items(value))
        result = unite(std::move(result), parse_map(ctx, item, key));
    if (result)
        result.reset(require(isl_union_map_coalesce(result.release()), "cannot coalesce ISL maps"));
    return result;
}

Value map_string(const Map &map)
{
    return map ? isl_string(isl_union_map_to_str(map.get())) : string("{}");
}

Value set_string(const Set &set)
{
    return isl_string(isl_union_set_to_str(set.get()));
}

ParameterSet parameters(const Set &set)
{
    return ParameterSet(require(isl_union_set_params(isl_union_set_copy(set.get())),
                                "cannot extract ISL parameters"));
}

Set map_domain(const Map &map)
{
    return Set(require(isl_union_map_domain(isl_union_map_copy(map.get())), "cannot compute map domain"));
}

Set map_range(const Map &map)
{
    return Set(require(isl_union_map_range(isl_union_map_copy(map.get())), "cannot compute map range"));
}

Map coalesced_map(isl_union_map *map)
{
    return Map(require(isl_union_map_coalesce(map), "cannot coalesce ISL map"));
}

Set coalesced_set(isl_union_set *set)
{
    return Set(require(isl_union_set_coalesce(set), "cannot coalesce ISL set"));
}

Map inverse(const Map &map)
{
    return coalesced_map(isl_union_map_reverse(isl_union_map_copy(map.get())));
}

Value access_summary(isl_ctx *ctx, const mlvm_k_value *payload, std::string_view family)
{
    const bool access = family == "access_relation";
    auto relation = access ? parse_map(ctx, argument(payload, "access"), "access")
                           : parse_maps(ctx, payload, "accesses");
    auto domain = parse_set(ctx, payload, "domain", true);
    auto result = object();
    if (!relation) {
        put(result.get(), "accesses", string("{}"));
        put(result.get(), "footprint", string("{}"));
        put(result.get(), "is_empty", boolean(true));
        return result;
    }
    relation.reset(require(mlvm_polyhedral_restrict(relation.get(), domain.get()), "cannot restrict accesses"));
    auto range = map_range(relation);
    range = coalesced_set(range.release());
    put(result.get(), access ? "access" : "accesses", map_string(relation));
    put(result.get(), "statements", set_string(map_domain(relation)));
    put(result.get(), "footprint", set_string(range));
    put(result.get(), "is_empty", boolean(checked_bool(isl_union_set_is_empty(range.get()))));
    if (access)
        put(result.get(), "inverse", map_string(inverse(relation)));
    else
        put(result.get(), "params", isl_string(isl_set_to_str(parameters(range).get())));
    return result;
}

Value partition(isl_ctx *ctx, const mlvm_k_value *payload)
{
    auto accesses = parse_maps(ctx, payload, "accesses");
    if (!accesses)
        throw std::invalid_argument("accesses must contain at least one access map");
    auto footprint = map_range(accesses);
    footprint = coalesced_set(footprint.release());
    Set remaining(isl_union_set_copy(footprint.get()));
    const auto *specs = argument(payload, "partitions");
    if (specs && specs->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("partitions must map names to ISL union-set strings");
    auto partitions = object();
    if (specs) {
        for (size_t i = 0; i < specs->as.object.len; ++i) {
            std::string_view name = specs->as.object.keys[i];
            auto area = read_set(ctx, specs->as.object.values[i], "partitions." + std::string(name));
            auto overlap = coalesced_set(isl_union_set_intersect(
                isl_union_set_copy(footprint.get()), isl_union_set_copy(area.get())));
            remaining.reset(require(isl_union_set_subtract(remaining.release(), area.release()),
                                    "cannot subtract partition"));
            put(partitions.get(), name, set_string(overlap));
        }
    }
    auto result = object();
    put(result.get(), "accesses", map_string(accesses));
    put(result.get(), "footprint", set_string(footprint));
    put(result.get(), "partitions", std::move(partitions));
    put(result.get(), "unpartitioned", set_string(coalesced_set(remaining.release())));
    return result;
}

Value closure_summary(isl_ctx *ctx, const mlvm_k_value *payload)
{
    auto dependences = parse_map(ctx, argument(payload, "dependences"), "dependences");
    isl_bool exact = isl_bool_error;
    Map closure(require(mlvm_polyhedral_closure(dependences.get(), &exact), "cannot close dependences"));
    Map cycles(require(isl_union_map_intersect(isl_union_map_copy(closure.get()),
                                              inverse(dependences).release()),
                       "cannot test dependence cycles"));
    auto result = object();
    put(result.get(), "dependences", map_string(coalesced_map(dependences.release())));
    put(result.get(), "closure", map_string(closure));
    put(result.get(), "exact", boolean(checked_bool(exact)));
    put(result.get(), "has_cycles", boolean(!checked_bool(isl_union_map_is_empty(cycles.get()))));
    return result;
}

Value domain_summary(isl_ctx *ctx, const mlvm_k_value *payload, std::string_view family)
{
    auto domain = parse_set(ctx, payload, "domain");
    auto context = parse_set(ctx, payload, "context", true);
    auto result = object();
    if (family == "iteration_domain") {
        domain.reset(require(mlvm_polyhedral_domain(domain.get(), context.get()),
                             "cannot normalize ISL domain"));
        put(result.get(), "params", isl_string(isl_set_to_str(parameters(domain).get())));
        put(result.get(), "lexmin", set_string(Set(isl_union_set_lexmin(isl_union_set_copy(domain.get())))));
        put(result.get(), "lexmax", set_string(Set(isl_union_set_lexmax(isl_union_set_copy(domain.get())))));
        put(result.get(), "is_empty", boolean(checked_bool(isl_union_set_is_empty(domain.get()))));
    } else {
        auto params = parameters(domain);
        if (context) {
            params.reset(require(isl_set_intersect(params.release(), parameters(context).release()),
                                 "cannot intersect parameter constraints"));
            domain = coalesced_set(isl_union_set_gist_params(domain.release(), isl_set_copy(params.get())));
        } else {
            domain = coalesced_set(domain.release());
        }
        params.reset(require(isl_set_coalesce(params.release()), "cannot coalesce parameter constraints"));
        const auto count = isl_set_dim(params.get(), isl_dim_param);
        if (count < 0)
            throw std::invalid_argument("cannot inspect ISL parameters");
        put(result.get(), "parameter_context", isl_string(isl_set_to_str(params.get())));
        put(result.get(), "parameter_count", integer(count));
        put(result.get(), "has_parameters", boolean(count > 0));
    }
    put(result.get(), "domain", set_string(domain));
    return result;
}

Value schedule_summary(isl_ctx *ctx, const mlvm_k_value *payload, std::string_view family)
{
    auto schedule = parse_map(ctx, argument(payload, "schedule"), "schedule");
    auto result = object();
    if (family == "schedule_legality") {
        auto dependences = parse_map(ctx, argument(payload, "dependences"), "dependences");
        if (!checked_bool(isl_union_map_is_single_valued(schedule.get())))
            throw std::invalid_argument("legality requires a single-valued schedule");
        Map violations(require(mlvm_polyhedral_violations(schedule.get(), dependences.get()),
                               "cannot evaluate schedule legality"));
        Map legal = coalesced_map(isl_union_map_subtract(isl_union_map_copy(dependences.get()),
                                                        isl_union_map_copy(violations.get())));
        put(result.get(), "schedule", map_string(coalesced_map(schedule.release())));
        put(result.get(), "dependences", map_string(coalesced_map(dependences.release())));
        put(result.get(), "legal_dependences", map_string(legal));
        put(result.get(), "violations", map_string(violations));
        put(result.get(), "is_legal", boolean(checked_bool(isl_union_map_is_empty(violations.get()))));
    } else if (family == "scattering") {
        const auto *input = argument(payload, "relation");
        if (!absent(input)) {
            auto relation = parse_map(ctx, input, "relation");
            schedule.reset(require(mlvm_polyhedral_apply_range(relation.get(), schedule.get()),
                                   "cannot scatter relation"));
        }
        schedule = coalesced_map(schedule.release());
        put(result.get(), "scattering", map_string(schedule));
        put(result.get(), "domain", set_string(map_domain(schedule)));
        put(result.get(), "timepoints", set_string(map_range(schedule)));
        put(result.get(), "inverse", map_string(inverse(schedule)));
    } else {
        auto context = parse_set(ctx, payload, "context", true);
        schedule.reset(require(mlvm_polyhedral_normalize_map(schedule.get(), context.get()),
                               "cannot normalize schedule"));
        put(result.get(), "schedule", map_string(schedule));
        put(result.get(), "domain", set_string(map_domain(schedule)));
        put(result.get(), "range", set_string(map_range(schedule)));
        put(result.get(), "reverse", map_string(inverse(schedule)));
        put(result.get(), "is_empty", boolean(checked_bool(isl_union_map_is_empty(schedule.get()))));
    }
    return result;
}

Value scop(isl_ctx *ctx, const mlvm_k_value *payload)
{
    auto domain = parse_set(ctx, payload, "domain");
    auto context = parse_set(ctx, payload, "context", true);
    auto accesses = parse_maps(ctx, payload, "accesses");
    domain.reset(require(isl_union_set_coalesce(domain.release()), "cannot coalesce domain"));
    unsigned flags = 0;
    if (mlvm_polyhedral_scop_reasons(domain.get(), context.get(), accesses.get(), &flags) < 0)
        throw std::invalid_argument("could not analyze SCoP");
    auto reasons = array();
    if (flags & MLVM_POLY_SCOP_EMPTY_DOMAIN)
        push(reasons.get(), string("empty-iteration-domain"));
    if (flags & MLVM_POLY_SCOP_MISSING_ACCESSES)
        push(reasons.get(), string("missing-memory-accesses"));
    if (flags & MLVM_POLY_SCOP_ACCESSES_OUTSIDE_DOMAIN)
        push(reasons.get(), string("accesses-do-not-intersect-domain"));
    if (flags & MLVM_POLY_SCOP_INCONSISTENT_CONTEXT)
        push(reasons.get(), string("domain-inconsistent-with-context"));
    std::unique_ptr<isl_set, IslDelete<isl_set_free>> parameters(
        isl_union_set_params(isl_union_set_copy(domain.get())));
    auto result = object();
    put(result.get(), "is_scop", boolean(!flags));
    put(result.get(), "domain", isl_string(isl_union_set_to_str(domain.get())));
    put(result.get(), "statements", clone(get(result.get(), "domain")));
    put(result.get(), "parameters", isl_string(isl_set_to_str(parameters.get())));
    put(result.get(), "accesses", map_string(accesses));
    put(result.get(), "reasons", std::move(reasons));
    return result;
}

Value dependences(isl_ctx *ctx, const mlvm_k_value *payload)
{
    auto domain = parse_set(ctx, payload, "domain", true);
    auto reads = parse_maps(ctx, payload, "reads");
    auto writes = parse_maps(ctx, payload, "writes");
    if (reads && domain)
        reads.reset(require(mlvm_polyhedral_restrict(reads.get(), domain.get()), "cannot restrict reads"));
    if (writes && domain)
        writes.reset(require(mlvm_polyhedral_restrict(writes.get(), domain.get()), "cannot restrict writes"));

    Map flow;
    Map anti;
    Map output;
    if (writes) {
        output.reset(require(mlvm_polyhedral_dependence(writes.get(), writes.get(), nullptr),
                             "cannot compute output dependences"));
        if (reads) {
            flow.reset(require(mlvm_polyhedral_dependence(writes.get(), reads.get(), nullptr),
                               "cannot compute flow dependences"));
            anti.reset(require(mlvm_polyhedral_dependence(reads.get(), writes.get(), nullptr),
                               "cannot compute anti-dependences"));
        }
    }

    auto result = object();
    put(result.get(), "reads", map_string(reads));
    put(result.get(), "writes", map_string(writes));
    put(result.get(), "flow", map_string(flow));
    put(result.get(), "anti", map_string(anti));
    put(result.get(), "output", map_string(output));
    auto all = unite(unite(std::move(flow), std::move(anti)), std::move(output));
    if (all)
        all.reset(require(isl_union_map_coalesce(all.release()), "cannot coalesce dependences"));
    const auto empty = all ? isl_union_map_is_empty(all.get()) : isl_bool_true;
    if (empty < 0)
        throw std::invalid_argument("cannot inspect ISL dependences");
    put(result.get(), "dependences", map_string(all));
    put(result.get(), "has_dependences", boolean(empty == isl_bool_false));
    return result;
}

Value tile(isl_ctx *ctx, const mlvm_k_value *payload)
{
    auto schedule = parse_map(ctx, argument(payload, "schedule"), "schedule");
    auto transform = parse_map(ctx, argument(payload, "tile_map"), "tile_map");
    Map tiled(require(mlvm_polyhedral_apply_range(schedule.get(), transform.get()), "cannot tile schedule"));
    auto result = object();
    schedule.reset(require(isl_union_map_coalesce(schedule.release()), "cannot coalesce schedule"));
    transform.reset(require(isl_union_map_coalesce(transform.release()), "cannot coalesce tile map"));
    put(result.get(), "schedule", map_string(schedule));
    put(result.get(), "tile_map", map_string(transform));
    put(result.get(), "tiled_schedule", map_string(tiled));
    Set range(isl_union_map_range(tiled.release()));
    put(result.get(), "tiled_range", isl_string(isl_union_set_to_str(range.get())));
    return result;
}

struct Bands {
    Value records = array();
    std::exception_ptr error;
};

isl_stat band(isl_schedule_node *node, unsigned depth, void *userdata) noexcept
{
    auto &bands = *static_cast<Bands *>(userdata);
    try {
        auto record = object();
        const auto count = isl_schedule_node_band_n_member(node);
        const auto permutable = isl_schedule_node_band_get_permutable(node);
        if (count < 0 || permutable < 0)
            throw std::invalid_argument("cannot inspect ISL schedule band");
        auto coincident = array();
        for (int i = 0; i < count; ++i) {
            const auto member = isl_schedule_node_band_member_get_coincident(node, i);
            if (member < 0)
                throw std::invalid_argument("cannot inspect ISL schedule dimension");
            push(coincident.get(), boolean(member == isl_bool_true));
        }
        Map partial(require(isl_union_map_coalesce(isl_schedule_node_band_get_partial_schedule_union_map(node)),
                            "cannot inspect partial schedule"));
        put(record.get(), "depth", integer(depth));
        put(record.get(), "members", integer(count));
        put(record.get(), "partial_schedule", map_string(partial));
        put(record.get(), "permutable", boolean(permutable == isl_bool_true));
        put(record.get(), "coincident", std::move(coincident));
        push(bands.records.get(), std::move(record));
        return isl_stat_ok;
    } catch (...) {
        bands.error = std::current_exception();
        return isl_stat_error;
    }
}

Map schedule_validity(isl_ctx *ctx, const mlvm_k_value *payload)
{
    const auto *valid = argument(payload, "validity");
    if (absent(valid))
        valid = argument(payload, "dependences");
    return absent(valid) ? Map{} : parse_map(ctx, valid, "validity");
}

Schedule compute_schedule(isl_ctx *ctx, const mlvm_k_value *payload, const Set &domain,
                          const Map &validity, bool measure_coincidence)
{
    const auto *prox = argument(payload, "proximity");
    auto proximity = absent(prox) ? Map{} : parse_map(ctx, prox, "proximity");
    if (!measure_coincidence || !validity)
        return Schedule(require(mlvm_polyhedral_schedule(domain.get(), validity.get(), proximity.get()),
                                "could not compute an ISL schedule"));

    // A band is a parallel candidate only if its coincidence constraints
    // include the ordered dependences that must not be carried by that band.
    auto *constraints = isl_schedule_constraints_on_domain(isl_union_set_copy(domain.get()));
    constraints = isl_schedule_constraints_set_validity(constraints, isl_union_map_copy(validity.get()));
    constraints = isl_schedule_constraints_set_proximity(
        constraints, isl_union_map_copy(proximity ? proximity.get() : validity.get()));
    constraints = isl_schedule_constraints_set_coincidence(constraints, isl_union_map_copy(validity.get()));
    return Schedule(require(isl_schedule_constraints_compute_schedule(constraints),
                            "could not compute an ISL schedule"));
}

Value schedule_result(isl_ctx *ctx, const mlvm_k_value *payload, bool emit_ast)
{
    auto domain = parse_set(ctx, payload, "domain");
    auto schedule = compute_schedule(ctx, payload, domain, schedule_validity(ctx, payload), false);
    Map map(isl_schedule_get_map(schedule.get()));
    auto result = object();
    if (emit_ast) {
        auto context = parse_set(ctx, payload, "context", true);
        map.reset(isl_union_map_intersect_domain(map.release(), isl_union_set_copy(domain.get())));
        std::unique_ptr<isl_ast_node, IslDelete<isl_ast_node_free>> ast(
            require(mlvm_polyhedral_ast(schedule.get(), domain.get(), context.get()),
                    "could not generate ISL AST"));
        put(result.get(), "ast", isl_string(isl_ast_node_to_str(ast.get())));
        put(result.get(), "backend", string("libisl"));
    } else {
        domain.reset(require(isl_union_set_coalesce(domain.release()), "cannot coalesce domain"));
        Bands bands;
        if (mlvm_polyhedral_visit_bands(schedule.get(), band, &bands) < 0) {
            if (bands.error)
                std::rethrow_exception(bands.error);
            throw std::invalid_argument("cannot visit ISL schedule bands");
        }
        put(result.get(), "band_count", integer(bands.records->as.array.len));
        put(result.get(), "bands", std::move(bands.records));
        put(result.get(), "schedule_tree", isl_string(isl_schedule_to_str(schedule.get())));
        auto backend = object();
        put(backend.get(), "libisl", boolean(true));
        put(backend.get(), "libisl_version", string(isl_version()));
        put(result.get(), "backend", std::move(backend));
    }
    map.reset(require(isl_union_map_coalesce(map.release()), "cannot coalesce schedule"));
    put(result.get(), "domain", isl_string(isl_union_set_to_str(domain.get())));
    put(result.get(), "schedule", map_string(map));
    return result;
}

Value parallelism(isl_ctx *ctx, const mlvm_k_value *payload)
{
    auto domain = parse_set(ctx, payload, "domain");
    auto schedule = compute_schedule(ctx, payload, domain, schedule_validity(ctx, payload), true);
    Bands bands;
    if (mlvm_polyhedral_visit_bands(schedule.get(), band, &bands) < 0) {
        if (bands.error)
            std::rethrow_exception(bands.error);
        throw std::invalid_argument("cannot visit ISL schedule bands");
    }

    auto dimensions = array(), candidates = array();
    long long dimension = 0;
    for (const auto *entry : items(bands.records.get())) {
        long long index = 0;
        for (const auto *bit : items(get(entry, "coincident"))) {
            auto record = object();
            put(record.get(), "dimension", integer(dimension));
            put(record.get(), "band_depth", clone(get(entry, "depth")));
            put(record.get(), "member", integer(index++));
            put(record.get(), "coincident", clone(bit));
            put(record.get(), "parallel", clone(bit));
            put(record.get(), "vectorizable", clone(bit));
            push(dimensions.get(), std::move(record));
            if (bit->as.boolean)
                push(candidates.get(), integer(dimension));
            ++dimension;
        }
    }
    auto result = object();
    put(result.get(), "schedule", map_string(coalesced_map(isl_schedule_get_map(schedule.get()))));
    put(result.get(), "bands", std::move(bands.records));
    put(result.get(), "dimensions", std::move(dimensions));
    put(result.get(), "parallel_dimensions", clone(candidates.get()));
    put(result.get(), "vector_dimensions", std::move(candidates));
    return result;
}

Value schedule_transform(isl_ctx *ctx, const mlvm_k_value *payload, std::string_view operation)
{
    auto validity = schedule_validity(ctx, payload);
    auto domain = parse_set(ctx, payload, "domain", true);
    const auto *input = argument(payload, "schedule");
    Map schedule;
    if (!absent(input)) {
        schedule = parse_map(ctx, input, "schedule");
    } else {
        if (!domain)
            throw std::invalid_argument("schedule transform requires a schedule or domain");
        auto tree = compute_schedule(ctx, payload, domain, validity, false);
        schedule = coalesced_map(isl_schedule_get_map(tree.get()));
    }
    schedule.reset(require(mlvm_polyhedral_restrict(schedule.get(), domain.get()), "cannot restrict schedule"));
    auto original_domain = map_domain(schedule);
    if (domain && !checked_bool(isl_union_set_is_equal(domain.get(), original_domain.get())))
        throw std::invalid_argument("schedule does not cover the supplied iteration domain");

    const auto *spec = argument(payload, "transform");
    if (absent(spec))
        spec = argument(payload, "tile_map");
    if (absent(spec))
        throw std::invalid_argument(std::string(operation) + " requires an explicit affine transform");
    auto transform = parse_map(ctx, spec, "transform");
    if (!checked_bool(isl_union_map_is_single_valued(schedule.get())) ||
        !checked_bool(isl_union_map_is_single_valued(transform.get())))
        throw std::invalid_argument("schedule and transform must be single-valued");
    Map transformed(require(mlvm_polyhedral_apply_range(schedule.get(), transform.get()),
                            "cannot transform ISL schedule"));
    if (!checked_bool(isl_union_set_is_equal(original_domain.get(), map_domain(transformed).get())))
        throw std::invalid_argument("transform does not cover the schedule range");
    if (validity && !checked_bool(mlvm_polyhedral_is_legal(transformed.get(), validity.get())))
        throw std::invalid_argument("transform violates supplied schedule dependences");

    auto result = object();
    put(result.get(), "operation", string(operation));
    put(result.get(), "input_schedule", map_string(schedule));
    put(result.get(), "transform", map_string(transform));
    put(result.get(), "schedule", map_string(transformed));
    put(result.get(), "changed", boolean(!checked_bool(isl_union_map_is_equal(schedule.get(), transformed.get()))));
    return result;
}

} // namespace

void require_interchange_legal(std::string_view domain_text, const mlvm_k_value *request)
{
    std::unique_ptr<isl_ctx, IslDelete<isl_ctx_free>> ctx(isl_ctx_alloc());
    if (!ctx)
        throw std::bad_alloc();
    isl_options_set_on_error(ctx.get(), ISL_ON_ERROR_CONTINUE);
    auto domain = read_set(ctx.get(), string(domain_text).get(), "iteration domain");
    const auto parse_accesses = [&](const char *key) {
        Map all;
        for (const auto *spec : items(get(request, key))) {
            auto access = parse_map(ctx.get(), spec, key);
            access.reset(require(mlvm_polyhedral_restrict(access.get(), domain.get()), "cannot restrict loop accesses"));
            if (!checked_bool(isl_union_set_is_equal(domain.get(), map_domain(access).get())))
                throw std::invalid_argument("loop memory access must describe every iteration's storage footprint");
            all = unite(std::move(all), std::move(access));
        }
        return all;
    };
    auto reads = parse_accesses("reads"), writes = parse_accesses("writes");
    if (!writes)
        return;
    auto hazard = [&](const Map &left, const Map &right) {
        return Map(require(mlvm_polyhedral_dependence(left.get(), right.get(), nullptr),
                           "cannot compute interchange dependence"));
    };
    auto dependences = hazard(writes, writes);
    if (reads)
        dependences = unite(unite(std::move(dependences), hazard(writes, reads)), hazard(reads, writes));
    auto original = parse_map(ctx.get(), string("{ S[i,j] -> [i,j] }").get(), "original schedule");
    auto transposed = parse_map(ctx.get(), string("{ S[i,j] -> [j,i] }").get(), "transposed schedule");
    Map forward(require(isl_union_map_lex_lt_union_map(isl_union_map_copy(original.get()),
                                                      isl_union_map_copy(original.get())),
                        "cannot order original loop iterations"));
    dependences.reset(require(isl_union_map_intersect(dependences.release(), forward.release()),
                              "cannot restrict ordered dependences"));
    if (!checked_bool(mlvm_polyhedral_is_legal(transposed.get(), dependences.get())))
        throw std::invalid_argument("loop interchange violates a memory dependence");
}

Value polyhedral(std::string_view kernel, std::string_view operation, const mlvm_k_value *payload,
                 const mlvm_k_value *)
{
    constexpr std::string_view prefix = "langsys.polyhedral.";
    if (!kernel.starts_with(prefix))
        return {};
    const auto family = kernel.substr(prefix.size());
    std::unique_ptr<isl_ctx, IslDelete<isl_ctx_free>> ctx(isl_ctx_alloc());
    if (!ctx)
        throw std::bad_alloc();
    isl_options_set_on_error(ctx.get(), ISL_ON_ERROR_CONTINUE);
    if (family == "scop_detection")
        return scop(ctx.get(), payload);
    if (family == "dependence")
        return dependences(ctx.get(), payload);
    if (family == "tile_schedule")
        return tile(ctx.get(), payload);
    if (family == "schedule" || family == "ast_generation")
        return schedule_result(ctx.get(), payload, family == "ast_generation");
    if (family == "access_relation" || family == "footprint")
        return access_summary(ctx.get(), payload, family);
    if (family == "array_partition")
        return partition(ctx.get(), payload);
    if (family == "dependence_closure")
        return closure_summary(ctx.get(), payload);
    if (family == "iteration_domain" || family == "parameter_context")
        return domain_summary(ctx.get(), payload, family);
    if (family == "schedule_legality" || family == "schedule_normalization" || family == "scattering")
        return schedule_summary(ctx.get(), payload, family);
    if (family == "schedule_transform")
        return schedule_transform(ctx.get(), payload, operation);
    if (family == "parallelism")
        return parallelism(ctx.get(), payload);
    return {};
}

} // namespace mlvm::ilkern::detail
