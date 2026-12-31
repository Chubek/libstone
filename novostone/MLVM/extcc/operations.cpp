#include "dependency_graph.hpp"
#include "emission.hpp"
#include "grammar.hpp"
#include "semantics.hpp"
#include "syntax_tree.hpp"
#include "type_rules.hpp"

#include <limits>

namespace mlvm::ilkern::detail {
namespace {

using namespace records;

Value register_record(Node source, std::string_view key, std::string_view entry_key)
{
    const auto *entry = require(get(source, entry_key), MLVM_K_OBJECT, entry_key);
    auto result = wrap(key, clone(get(source, key)));
    push(get(result.get(), key), clone(entry));
    const DependencyGraph graph(result.get(), key);
    graph.require_acyclic();
    return result;
}

Value phase_timings(Node source, const DependencyGraph &graph)
{
    auto samples = object();
    long long total = 0;
    for (auto sample : sequence(get(source, "timings"), "phase timings")) {
        const auto id = name(get(sample, "id"), "phase id");
        graph.lookup(id);
        const auto start = nonnegative(get(sample, "start_ns"), "start_ns");
        const auto end = nonnegative(get(sample, "end_ns"), "end_ns");
        if (end < start || total > std::numeric_limits<long long>::max() - (end - start))
            throw std::invalid_argument("invalid phase duration or total duration overflow");
        const auto *previous = get(samples.get(), id);
        const auto duration = (previous ? previous->as.integer : 0) + (end - start);
        total += end - start;
        put(samples.get(), id, integer(duration));
    }
    auto result = wrap("phase_time_ns", std::move(samples));
    put(result.get(), "total_work_ns", integer(total));
    return result;
}

Value phase_status(Node source, const DependencyGraph &graph)
{
    const auto *states = require(get(source, "states"), MLVM_K_OBJECT, "phase states");
    for (size_t i = 0; i < states->as.object.len; ++i)
        graph.lookup(states->as.object.keys[i]);
    std::vector<std::string_view> status;
    for (const auto id : graph.names) {
        const auto *value = get(states, id);
        const auto state = value ? name(value, "phase state") : "pending";
        if (state != "pending" && state != "running" && state != "completed" && state != "failed")
            throw std::invalid_argument("unknown phase state");
        status.push_back(state);
    }
    auto ready = array();
    auto blocked = array();
    std::set<size_t> waiting;
    for (size_t i = 0; i < status.size(); ++i)
        if (status[i] != "completed")
            waiting.insert(graph.successors[i].begin(), graph.successors[i].end());
    for (size_t i = 0; i < status.size(); ++i) {
        if (status[i] != "pending" && waiting.contains(i))
            throw std::invalid_argument("phase started before all dependencies completed");
        if (status[i] == "pending")
            push(waiting.contains(i) ? blocked.get() : ready.get(), string(graph.names[i]));
    }
    auto result = wrap("ready", std::move(ready));
    put(result.get(), "blocked", std::move(blocked));
    put(result.get(), "states", clone(states));
    return result;
}

Value phases(std::string_view operation, Node source)
{
    if (operation == "register_phase")
        return register_record(source, "phases", "phase");
    if (operation != "compute_phase_graph" && operation != "schedule_phases" &&
        operation != "detect_phase_cycles" && operation != "parallelize_independent" &&
        operation != "record_phase_timing" && operation != "report_phase_status")
        return {};
    DependencyGraph graph(source, "phases");
    if (operation == "compute_phase_graph")
        return graph.graph();
    if (operation == "detect_phase_cycles") {
        auto result = wrap("has_cycle", boolean(!graph.blocked.empty()));
        put(result.get(), "blocked", graph.ids(graph.blocked));
        return result;
    }
    graph.require_acyclic();
    if (operation == "schedule_phases")
        return wrap("schedule", graph.order());
    if (operation == "parallelize_independent")
        return wrap("batches", graph.ready_sets());
    if (operation == "record_phase_timing")
        return phase_timings(source, graph);
    return phase_status(source, graph);
}

std::set<std::string_view> declared_names(Node entry, std::string_view key)
{
    std::set<std::string_view> names;
    if (const auto *value = get(entry, key))
        for (auto item : sequence(value, key))
            if (!names.insert(name(item, key)).second)
                throw std::invalid_argument("duplicate name in " + std::string(key));
    return names;
}

Value pass_conflicts(const DependencyGraph &graph)
{
    if (graph.names.size() > 512)
        throw std::invalid_argument("conflict analysis supports at most 512 passes");
    std::vector<std::set<size_t>> reachable(graph.names.size());
    for (auto layer = graph.layers.rbegin(); layer != graph.layers.rend(); ++layer) {
        for (auto position : *layer) {
            for (auto dependent : graph.successors[position]) {
                reachable[position].insert(dependent);
                reachable[position].insert(reachable[dependent].begin(), reachable[dependent].end());
            }
        }
    }
    std::vector<std::set<std::string_view>> reads, writes;
    for (auto pass : graph.declarations) {
        reads.push_back(declared_names(pass, "reads"));
        writes.push_back(declared_names(pass, "writes"));
    }
    auto conflicts = array();
    for (size_t left = 0; left < graph.names.size(); ++left) {
        for (size_t right = left + 1; right < graph.names.size(); ++right) {
            if (reachable[left].contains(right) || reachable[right].contains(left))
                continue;
            std::set<std::string_view> resources;
            for (auto resource : writes[left])
                if (reads[right].contains(resource) || writes[right].contains(resource))
                    resources.insert(resource);
            for (auto resource : writes[right])
                if (reads[left].contains(resource))
                    resources.insert(resource);
            if (!resources.empty()) {
                auto conflict = wrap("passes", graph.ids({left, right}));
                auto affected = array();
                for (auto resource : resources)
                    push(affected.get(), string(resource));
                put(conflict.get(), "resources", std::move(affected));
                push(conflicts.get(), std::move(conflict));
            }
        }
    }
    return conflicts;
}

Value inline_pass_sequences(Node source, const DependencyGraph &graph)
{
    const auto *groups = require(get(source, "sequences"), MLVM_K_OBJECT, "named pass sequences");
    if (groups->as.object.len > 128)
        throw std::invalid_argument("too many named pass sequences");
    for (size_t i = 0; i < groups->as.object.len; ++i) {
        const std::string_view id = groups->as.object.keys[i];
        if (id.empty() || graph.index.contains(id))
            throw std::invalid_argument("invalid or ambiguous pass sequence name");
        sequence(groups->as.object.values[i], "pass sequence");
    }
    std::set<std::string_view> expanding;
    std::set<size_t> seen;
    std::vector<std::set<size_t>> dependencies(graph.names.size());
    for (size_t position = 0; position < graph.names.size(); ++position)
        for (auto dependent : graph.successors[position])
            dependencies[dependent].insert(position);
    auto flattened = array();
    size_t visited = 0;
    const auto expand = [&](auto &&self, Node entries) -> void {
        for (auto entry : sequence(entries, "pass sequence")) {
            if (++visited > record_limit)
                throw std::invalid_argument("pass sequence exceeds the expansion limit");
            const auto id = name(entry, "pass or sequence id");
            if (const auto *group = get(groups, id)) {
                if (expanding.size() == 32 || !expanding.insert(id).second)
                    throw std::invalid_argument("cyclic or over-nested pass sequence");
                self(self, group);
                expanding.erase(id);
            } else {
                const auto position = graph.lookup(id);
                const auto &required = dependencies[position];
                if (!std::includes(seen.begin(), seen.end(), required.begin(), required.end()))
                    throw std::invalid_argument("pass sequence violates its declared dependencies");
                push(flattened.get(), string(id));
                seen.insert(position);
            }
        }
    };
    expand(expand, get(source, "sequence"));
    return wrap("passes", std::move(flattened));
}

Value weave(std::string_view operation, Node source)
{
    if (operation == "register_pass")
        return register_record(source, "passes", "pass");
    if (operation != "resolve_pass_order" && operation != "weave_extension_passes" &&
        operation != "detect_pass_conflicts" && operation != "validate_pass_graph" &&
        operation != "schedule_weave" && operation != "rewind_on_extension_change" &&
        operation != "inline_pass_sequences")
        return {};
    DependencyGraph graph(source, "passes");
    if (operation == "validate_pass_graph") {
        auto result = wrap("valid", boolean(graph.blocked.empty()));
        put(result.get(), "blocked", graph.ids(graph.blocked));
        return result;
    }
    graph.require_acyclic();
    if (operation == "resolve_pass_order")
        return wrap("schedule", graph.order());
    if (operation == "inline_pass_sequences")
        return inline_pass_sequences(source, graph);
    if (operation == "detect_pass_conflicts")
        return wrap("conflicts", pass_conflicts(graph));
    if (operation == "rewind_on_extension_change") {
        const auto extension = name(get(source, "extension"), "changed extension");
        std::set<size_t> affected;
        auto invalidated = array();
        bool known = false;
        for (const auto &layer : graph.layers) {
            for (auto position : layer) {
                if (text(get(graph.declarations[position], "extension")) == extension) {
                    known = true;
                    affected.insert(position);
                }
                if (affected.contains(position)) {
                    push(invalidated.get(), string(graph.names[position]));
                    affected.insert(graph.successors[position].begin(), graph.successors[position].end());
                }
            }
        }
        if (!known)
            throw std::invalid_argument("no registered passes for changed extension");
        return wrap("invalidated", std::move(invalidated));
    }
    const auto conflicts = pass_conflicts(graph);
    if (conflicts->as.array.len != 0)
        throw std::invalid_argument("add ordering constraints for passes with conflicting effects");
    if (operation == "schedule_weave")
        return wrap("batches", graph.ready_sets());

    auto result = wrap("graph", graph.graph());
    put(result.get(), "schedule", graph.order());
    return result;
}

void check_extension(Node manifest, std::string_view compiler_version)
{
    name(get(manifest, "id"), "extension id");
    name(get(manifest, "version"), "extension version");
    const auto *required_version = get(manifest, "compiler_version");
    if (required_version && name(required_version, "required compiler version") != compiler_version)
        throw std::invalid_argument("extension is incompatible with the supplied compiler version");
    declared_names(manifest, "capabilities");
    if (const auto *active = get(manifest, "active"))
        flag(active, "extension active flag");
}

void check_registry(const DependencyGraph &graph, std::string_view compiler_version)
{
    graph.require_acyclic();
    for (auto manifest : graph.declarations) {
        check_extension(manifest, compiler_version);
        const bool active = get(manifest, "active") && flag(get(manifest, "active"), "extension active flag");
        const auto dependencies = declared_names(manifest, "depends_on");
        if (active) {
            for (auto dependency : dependencies) {
                const auto *dep = graph.declarations[graph.lookup(dependency)];
                if (!get(dep, "active") || !flag(get(dep, "active"), "extension active flag"))
                    throw std::invalid_argument("active extension has an inactive dependency");
            }
        }
        if (const auto *versions = get(manifest, "requires_versions")) {
            require(versions, MLVM_K_OBJECT, "required dependency versions");
            for (size_t i = 0; i < versions->as.object.len; ++i) {
                const auto dependency = versions->as.object.keys[i];
                if (!dependencies.contains(dependency))
                    throw std::invalid_argument("version constraint for an undeclared extension dependency");
                const auto expected = name(versions->as.object.values[i], "required dependency version");
                const auto *dep = graph.declarations[graph.lookup(dependency)];
                if (text(get(dep, "version")) != expected)
                    throw std::invalid_argument("extension dependency version mismatch");
            }
        }
    }
}

Value extensions(std::string_view operation, Node source)
{
    if (operation != "discover_extensions" && operation != "load_extension" &&
        operation != "validate_extension" && operation != "resolve_dependencies" &&
        operation != "activate_extension" && operation != "deactivate_extension" &&
        operation != "reload_extension" && operation != "query_extension_capability")
        return {};
    const auto *compiler = get(source, "compiler_version");
    const auto version = compiler ? name(compiler, "compiler version") : std::string_view{};
    if (operation == "discover_extensions") {
        const DependencyGraph candidates(source, "manifests");
        check_registry(candidates, version);
        return wrap("extensions", clone(get(source, "manifests")));
    }
    if (operation == "validate_extension") {
        const auto *manifest = get(source, "manifest");
        check_extension(manifest, version);
        declared_names(manifest, "depends_on");
        if (const auto *registry = get(source, "extensions")) {
            const auto extensions = sequence(registry, "extensions");
            auto merged = array();
            for (auto entry : extensions)
                if (text(get(entry, "id")) != text(get(manifest, "id")))
                    push(merged.get(), clone(entry));
            push(merged.get(), clone(manifest));
            const auto tentative = wrap("extensions", std::move(merged));
            check_registry(DependencyGraph(tentative.get(), "extensions"), version);
        }
        return wrap("valid", boolean(true));
    }
    const DependencyGraph graph(source, "extensions");
    check_registry(graph, version);
    if (operation == "resolve_dependencies")
        return wrap("order", graph.order());
    if (operation == "load_extension" || operation == "reload_extension") {
        const auto *manifest = get(source, "manifest");
        check_extension(manifest, version);
        const auto id = text(get(manifest, "id"));
        auto replacement = clone(manifest);
        const bool reload = operation == "reload_extension";
        if (reload) {
            const auto position = graph.lookup(id);
            const auto *active = get(graph.declarations[position], "active");
            put(replacement.get(), "active", boolean(active && flag(active, "extension active flag")));
        } else {
            if (graph.index.contains(id))
                throw std::invalid_argument("extension already loaded");
            put(replacement.get(), "active", boolean(false));
        }
        auto registry = array();
        for (size_t position = 0; position < graph.names.size(); ++position)
            push(registry.get(), graph.names[position] == id ? std::move(replacement) : clone(graph.declarations[position]));
        if (!reload)
            push(registry.get(), std::move(replacement));
        auto result = wrap("extensions", std::move(registry));
        check_registry(DependencyGraph(result.get(), "extensions"), version);
        return result;
    }
    const auto position = graph.lookup(name(get(source, "id"), "extension id"));
    if (operation == "query_extension_capability") {
        const auto capability = name(get(source, "capability"), "extension capability");
        const auto manifest = graph.declarations[position];
        const auto *active = get(manifest, "active");
        auto result = wrap("declared", boolean(declared_names(manifest, "capabilities").contains(capability)));
        put(result.get(), "active", boolean(active && flag(active, "extension active flag")));
        return result;
    }
    auto result = wrap("extensions", clone(get(source, "extensions")));
    // Validate the new state before exposing it; activation does not silently
    // start other extensions, and deactivation cannot break active dependents.
    put(get(result.get(), "extensions")->as.array.items[position], "active",
        boolean(operation == "activate_extension"));
    check_registry(DependencyGraph(result.get(), "extensions"), version);
    return result;
}

} // namespace

Value extension_phase_pipeline(const mlvm_k_value *source)
{
    const DependencyGraph graph(source, "phases");
    graph.require_acyclic();
    auto stages = array();
    for (const auto &layer : graph.layers) {
        for (auto index : layer) {
            const auto *stage = require(get(graph.declarations[index], "stage"), MLVM_K_OBJECT, "phase executor stage");
            name(get(stage, "module"), "phase executor module");
            name(get(stage, "operation"), "phase executor operation");
            if (const auto *options = get(stage, "options"))
                require(options, MLVM_K_OBJECT, "phase executor options");
            push(stages.get(), clone(stage));
        }
    }
    auto result = wrap("stages", std::move(stages));
    put(result.get(), "data", clone(get(source, "data")));
    return result;
}

Value extension_compiler(std::string_view kernel, std::string_view operation, const mlvm_k_value *source)
{
    if (kernel == "xphase")
        return phases(operation, source);
    if (kernel == "xweave")
        return weave(operation, source);
    if (kernel == "xext")
        return extensions(operation, source);
    if (kernel == "xpg")
        return grammar_operations(operation, source);
    if (kernel == "xst")
        return syntax_tree(operation, source);
    if (kernel == "xtr")
        return type_operations(operation, source);
    if (kernel == "xsem")
        return semantic_operations(operation, source);
    if (kernel == "xcg")
        return emission_operations(operation, source);
    return {};
}

} // namespace mlvm::ilkern::detail
