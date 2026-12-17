#include "detail.hpp"
#include "../catalog.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace mlvm::ilkern::detail {
namespace {

bool present(const mlvm_k_value *value)
{
    return value && value->kind != MLVM_K_NULL;
}

bool truthy(const mlvm_k_value *value)
{
    if (!present(value))
        return false;
    switch (value->kind) {
    case MLVM_K_BOOL: return value->as.boolean != 0;
    case MLVM_K_INTEGER: return value->as.integer != 0;
    case MLVM_K_NUMBER: return value->as.number != 0;
    case MLVM_K_STRING: return !text(value).empty();
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    case MLVM_K_NULL: return false;
    }
    return false;
}

Value mapping(const mlvm_k_value *value)
{
    if (value && value->kind == MLVM_K_OBJECT)
        return clone(value);
    auto result = object();
    if (present(value))
        put(result.get(), "data", clone(value));
    return result;
}

const mlvm_k_value *unwrap(const mlvm_k_value *value, std::string_view key)
{
    if (const auto *inner = get(value, key))
        return inner;
    return value;
}

Value wrapped(std::string_view key, Value value)
{
    auto result = object();
    put(result.get(), key, std::move(value));
    return result;
}

void set_default(mlvm_k_value *target, std::string_view key, Value value)
{
    if (!get(target, key))
        put(target, key, std::move(value));
}

Value to_array(const mlvm_k_value *value)
{
    auto result = array();
    for (const auto *item : items(value))
        push(result.get(), clone(item));
    return result;
}

void append_field(mlvm_k_value *target, std::string_view key, Value value)
{
    auto *field = get(target, key);
    if (!field) {
        put(target, key, array());
        field = get(target, key);
    }
    if (field->kind != MLVM_K_ARRAY)
        throw std::invalid_argument(std::string(key) + " must be an array");
    push(field, std::move(value));
}

// These ranges are used only on owned copies. A caller may edit the records
// or replace their child arrays, but must keep the records themselves alive.
std::vector<mlvm_k_value *> records(mlvm_k_value *value, std::string_view key)
{
    auto *field = get(value, key);
    std::vector<mlvm_k_value *> result;
    if (field && field->kind == MLVM_K_OBJECT)
        result.push_back(field);
    if (field && field->kind == MLVM_K_ARRAY)
        for (size_t i = 0; i < field->as.array.len; ++i) {
            auto *item = field->as.array.items[i];
            if (item->kind == MLVM_K_OBJECT)
                result.push_back(item);
        }
    return result;
}

bool function_kind(std::string_view kind)
{
    return kind == "function" || kind == "func" || kind == "method" || kind == "lambda";
}

// Preorder visit over the nested AST values in field and array order.
void collect_ast(const mlvm_k_value *value, std::vector<const mlvm_k_value *> &nodes)
{
    if (!value)
        return;
    if (value->kind == MLVM_K_ARRAY) {
        for (const auto *child : items(value))
            collect_ast(child, nodes);
    } else if (value->kind == MLVM_K_OBJECT) {
        if (!text(get(value, "kind")).empty())
            nodes.push_back(value);
        for (size_t i = 0; i < value->as.object.len; ++i)
            collect_ast(value->as.object.values[i], nodes);
    }
}

const mlvm_k_value *ast_root(const mlvm_k_value *value)
{
    return unwrap(unwrap(value, "hir"), "root");
}

Value ast_import(std::string_view op, const mlvm_k_value *value, const mlvm_k_value *payload)
{
    if (op == "attach_source") {
        auto result = mapping(unwrap(value, "module"));
        if (const auto *source = get(payload, "source"); present(source))
            put(result.get(), "source", clone(source));
        return wrapped("module", std::move(result));
    }
    if (op != "import_ast" && op != "map_kind" && op != "emit_hir")
        return {};

    auto root = mapping(ast_root(value));
    std::vector<const mlvm_k_value *> nodes;
    if (!text(get(root.get(), "kind")).empty())
        collect_ast(root.get(), nodes);

    auto output = array();
    if (op == "map_kind") {
        const auto *kinds = get(payload, "mapping");
        for (const auto *node : nodes) {
            const auto *kind = get(node, "kind");
            const auto *mapped = get(kinds, text(kind));
            auto entry = object();
            put(entry.get(), "kind", clone(kind));
            put(entry.get(), "ilkern_op", clone(mapped ? mapped : kind));
            push(output.get(), std::move(entry));
        }
        return wrapped("mapping", std::move(output));
    }
    if (op == "emit_hir") {
        for (const auto *node : nodes) {
            if (!function_kind(text(get(node, "kind"))))
                continue;
            auto function = object();
            const auto *name = get(node, "name");
            put(function.get(), "name", name ? clone(name) : string("fn"));
            put(function.get(), "source_ast", clone(node));
            push(output.get(), std::move(function));
        }
        auto result = wrapped("functions", std::move(output));
        put(result.get(), "source_nodes", integer(nodes.size()));
        return wrapped("module", std::move(result));
    }
    for (const auto *node : nodes)
        push(output.get(), clone(node));
    auto hir = wrapped("root", std::move(root));
    put(hir.get(), "nodes", std::move(output));
    put(hir.get(), "count", integer(nodes.size()));
    return wrapped("hir", std::move(hir));
}

Value ensure_function_shape(const mlvm_k_value *value)
{
    auto result = mapping(value);
    set_default(result.get(), "name", string("anonymous"));
    set_default(result.get(), "blocks", array());
    set_default(result.get(), "locals", array());
    set_default(result.get(), "entry", string("entry"));
    return result;
}

// Promote already explicit IR from a frontend function while preserving its
// source AST. Raw syntax remains in HIR for the frontend's own lowering rules.
Value project_ast_function(const mlvm_k_value *value)
{
    auto result = mapping(value);
    const auto *source = get(value, "source_ast");
    if (!source && function_kind(text(get(value, "kind")))) {
        source = value;
        put(result.get(), "source_ast", clone(source));
    }
    for (const auto *key : {"name", "blocks", "locals", "entry", "params", "results",
                            "type", "signature", "instructions"}) {
        if (const auto *field = get(source, key); field && !get(result.get(), key))
            put(result.get(), key, clone(field));
    }
    const auto *body = get(source ? source : value, "body");
    if (const auto *blocks = get(body, "blocks"); blocks && !get(result.get(), "blocks"))
        put(result.get(), "blocks", clone(blocks));
    if (!get(result.get(), "instructions") && !get(result.get(), "blocks")) {
        if (const auto *instructions = get(body, "instructions")) {
            put(result.get(), "instructions", clone(instructions));
        } else if (body && body->kind == MLVM_K_ARRAY) {
            const auto body_items = items(body);
            if (!body_items.empty() && std::ranges::all_of(body_items, [](const auto *node) {
                    return !text(get(node, "op")).empty();
                }))
                put(result.get(), "instructions", clone(body));
        }
    }
    if (const auto *instructions = get(result.get(), "instructions");
        instructions && !get(result.get(), "blocks")) {
        auto entry = wrapped("instructions", to_array(instructions));
        put(entry.get(), "name", string(text(get(result.get(), "entry"), "entry")));
        auto blocks = array();
        push(blocks.get(), std::move(entry));
        put(result.get(), "blocks", std::move(blocks));
    }
    return result;
}

Value builder_function(std::string_view op, const mlvm_k_value *input, const mlvm_k_value *payload)
{
    Value source;
    if (op == "lower_ast") {
        source = project_ast_function(input);
        input = source.get();
    }
    auto result = ensure_function_shape(input);
    auto *function = result.get();
    if (op == "lower_ast") {
        set_default(function, "level", string("HIL"));
    } else if (op == "build_hir_function") {
        if (const auto *name = get(payload, "name"))
            put(function, "name", clone(name));
        const auto *signature = get(payload, "signature");
        put(function, "signature", signature ? clone(signature) : object());
    } else if (op == "hoist_expr") {
        set_default(function, "hoisted", array());
    } else if (op == "lower_hir") {
        put(function, "level", string("MIR"));
    } else if (op == "lower_control") {
        put(function, "control_lowered", boolean(true));
    } else if (op == "lower_mir") {
        put(function, "level", string("LIR"));
    } else if (op == "emit_lir") {
        set_default(function, "lir", array());
    } else if (op == "linearize_blocks") {
        auto order = array();
        for (const auto *block : items(get(function, "blocks")))
            push(order.get(), clone(get(block, "name")));
        put(function, "linear_order", std::move(order));
    } else if (op == "canonicalize_names") {
        for (auto *block : records(function, "blocks"))
            for (auto *instruction : records(block, "instructions")) {
                const auto name = text(get(instruction, "result"));
                if (!name.empty() && !name.starts_with('%'))
                    put(instruction, "result", string("%" + std::string(name)));
            }
    } else if (op == "materialize_temporaries" || op == "name_registers") {
        const bool registers = op == "name_registers";
        const char *prefix = registers ? "%r" : "%t";
        std::unordered_set<std::string> used;
        for (auto *block : records(function, "blocks"))
            for (auto *instruction : records(block, "instructions"))
                if (const auto name = text(get(instruction, "result")); !name.empty())
                    used.emplace(name);
        for (const auto *param : items(get(function, "params"))) {
            const auto name = text(param, text(get(param, "name")));
            if (!name.empty())
                used.emplace(name);
        }
        auto assigned = array();
        size_t next = 0;
        for (auto *block : records(function, "blocks"))
            for (auto *instruction : records(block, "instructions")) {
                const auto *name = get(instruction, "result");
                const bool missing = registers
                    ? !present(name) || (name->kind == MLVM_K_STRING && text(name).empty())
                    : !truthy(name);
                if (!missing)
                    continue;
                std::string new_name;
                do {
                    new_name = prefix + std::to_string(next++);
                } while (!used.insert(new_name).second);
                put(instruction, "result", string(new_name));
                push(assigned.get(), string(new_name));
            }
        if (registers)
            put(function, "register_names", integer(assigned->as.array.len));
        else
            put(function, "temporaries", std::move(assigned));
    }
    return result;
}

Value build(std::string_view kernel, std::string_view op, const mlvm_k_value *value,
            const mlvm_k_value *payload)
{
    if (kernel == "hir_builder") {
        if (op != "lower_ast" && op != "build_hir_function" && op != "hoist_expr" &&
            op != "canonicalize_names")
            return {};
    } else if (kernel == "mir_builder") {
        if (op != "lower_hir" && op != "build_mir_module" && op != "lower_control" &&
            op != "materialize_temporaries")
            return {};
    } else if (op != "lower_mir" && op != "emit_lir" && op != "linearize_blocks" &&
               op != "name_registers") {
        return {};
    }

    value = unwrap(unwrap(value, "module"), "function");
    if (op == "lower_ast")
        value = ast_root(value);
    const auto *functions = get(value, "functions");
    if (functions || (op == "lower_ast" && !function_kind(text(get(value, "kind"))) &&
                      !text(get(value, "kind")).empty())) {
        std::vector<const mlvm_k_value *> input;
        if (functions) {
            input = items(functions);
        } else {
            collect_ast(value, input);
            std::erase_if(input, [](const auto *node) {
                return !function_kind(text(get(node, "kind")));
            });
        }
        if (functions || !input.empty()) {
            auto result = mapping(value);
            auto projected = array();
            for (const auto *function : input)
                push(projected.get(), builder_function(op, function, payload));
            put(result.get(), "functions", std::move(projected));
            if (op == "lower_ast")
                set_default(result.get(), "level", string("HIL"));
            else if (op == "lower_hir" || op == "build_mir_module")
                put(result.get(), "level", string("MIR"));
            else if (op == "lower_mir")
                put(result.get(), "level", string("LIR"));
            return wrapped("module", std::move(result));
        }
    }
    auto function = builder_function(op, value, payload);
    if (op == "build_mir_module") {
        auto projected = array();
        push(projected.get(), std::move(function));
        auto result = wrapped("functions", std::move(projected));
        put(result.get(), "level", string("MIR"));
        return wrapped("module", std::move(result));
    }
    return wrapped("function", std::move(function));
}

Value strings(std::initializer_list<std::string_view> values)
{
    auto result = array();
    for (const auto value : values)
        push(result.get(), string(value));
    return result;
}

Value langsys_advertisement(std::string_view name, std::string_view layer,
                            std::initializer_list<std::string_view> operations,
                            std::initializer_list<std::string_view> inputs,
                            std::initializer_list<std::string_view> outputs)
{
    auto advertisement = wrapped("name", string(name));
    put(advertisement.get(), "version", string("1.0.0"));
    put(advertisement.get(), "endpoints", object());
    auto capabilities = wrapped("operations", strings(operations));
    put(capabilities.get(), "input_types", strings(inputs));
    put(capabilities.get(), "output_types", strings(outputs));
    put(advertisement.get(), "capabilities", std::move(capabilities));
    auto resources = wrapped("memory_mb", integer(64));
    put(resources.get(), "compute_intensity", string("medium"));
    put(advertisement.get(), "resources", std::move(resources));
    auto metadata = wrapped("layer", string(layer));
    put(metadata.get(), "device", string("cpu"));
    put(metadata.get(), "operations", strings(operations));
    put(advertisement.get(), "metadata", std::move(metadata));
    return advertisement;
}

Value vtable_profile(std::string_view op, const mlvm_k_value *value,
                     const mlvm_k_value *payload)
{
    value = unwrap(value, "vtable");
    if (op == "build_vtable") {
        auto table = mapping(value);
        set_default(table.get(), "class", string("Object"));
        set_default(table.get(), "methods", array());
        return wrapped("vtable", std::move(table));
    }
    if (op == "add_method") {
        auto table = mapping(value);
        if (const auto *method = get(payload, "method"); present(method))
            append_field(table.get(), "methods", clone(method));
        return wrapped("vtable", std::move(table));
    }
    if (op == "describe_vtable") {
        auto result = wrapped("class", clone(get(value, "class")));
        put(result.get(), "methods", to_array(get(value, "methods")));
        return result;
    }
    if (op == "emit_virtual_thunk") {
        auto thunk = wrapped("kind", string("vtable"));
        put(thunk.get(), "class", string(text(get(value, "class"), "Object")));
        put(thunk.get(), "methods", to_array(get(value, "methods")));
        put(thunk.get(), "dispatch", string("indirect"));
        auto result = wrapped("thunk", std::move(thunk));
        put(result.get(), "langsys_vtable",
            langsys_advertisement("langsys.generator.vtable", "generator",
                                  {"layout_vtable", "layout_itable"},
                                  {"class-hierarchy"}, {"vtable-layout"}));
        return result;
    }
    return {};
}

Value compute_profile(std::string_view op, const mlvm_k_value *value,
                      const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (op != "describe_compute_backend" && op != "select_backend_kernel" &&
        op != "apply_compute_backend_profile")
        return {};
    auto listed = compute("ilkern.compute.backend_relay", "list_compute_backends",
                          payload, options);
    if (!listed)
        return {};
    if (op == "describe_compute_backend") {
        put(listed.get(), "profile", string("compute-backend"));
        return listed;
    }
    value = unwrap(value, "module");
    const mlvm_k_value *target = get(payload, "target");
    if (!target)
        target = get(payload, "backend");
    if (!target)
        target = get(get(value, "compute"), "target");
    if (!target)
        target = get(value, "target");
    if (!target)
        target = get(value, "backend");

    std::string key;
    if (truthy(target)) {
        if (target->kind != MLVM_K_STRING)
            throw std::invalid_argument("compute backend must be a string");
        for (const unsigned char ch : text(target))
            if (ch != '-' && ch != '_')
                key.push_back(static_cast<char>(std::tolower(ch)));
    } else {
        key = "spirv";
    }
    const mlvm_k_value *backend = nullptr;
    for (const auto *spec : items(get(listed.get(), "backends"))) {
        const auto aliases = items(get(spec, "aliases"));
        if (text(get(spec, "name")) == key ||
            std::ranges::any_of(aliases, [&](const auto *alias) { return text(alias) == key; })) {
            backend = spec;
            break;
        }
    }
    if (!backend)
        throw std::invalid_argument("unsupported compute backend: '" + key + "'");
    auto result = wrapped("backend", clone(backend));
    if (op == "select_backend_kernel")
        return result;

    auto projected = module(value);
    auto compute_fields = mapping(get(projected.get(), "compute"));
    put(compute_fields.get(), "target", clone(get(backend, "name")));
    put(compute_fields.get(), "backend_module", clone(get(backend, "module")));
    put(compute_fields.get(), "artifact", clone(get(backend, "artifact")));
    put(compute_fields.get(), "resource_model", clone(get(backend, "resource_model")));
    set_default(compute_fields.get(), "execution", string("simt"));
    put(projected.get(), "target", clone(get(backend, "name")));
    put(projected.get(), "profile", string("compute-backend"));
    put(projected.get(), "compute", std::move(compute_fields));
    const auto dialects = items(get(projected.get(), "dialects"));
    if (std::ranges::none_of(dialects, [](const auto *dialect) { return text(dialect) == "compute"; }))
        append_field(projected.get(), "dialects", string("compute"));
    put(result.get(), "module", std::move(projected));
    return result;
}

Value profile(std::string_view kernel, std::string_view op, const mlvm_k_value *value,
              const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (kernel == "vtable_profile")
        return vtable_profile(op, value, payload);
    if (kernel == "compute_backend_profile")
        return compute_profile(op, value, payload, options);
    if (!kernel.ends_with("_profile"))
        return {};
    kernel.remove_suffix(std::string_view("_profile").size());
    const std::string name(kernel);
    std::string_view level;
    if (kernel == "hil")
        level = "HIL";
    else if (kernel == "mir")
        level = "MIR";
    else if (kernel == "lir")
        level = "LIR";
    else if (kernel != "llvm" && kernel != "mlir" && kernel != "oop" && kernel != "qbe")
        return {};

    auto result = mapping(unwrap(value, "module"));
    if (op == "describe_" + name) {
        auto description = wrapped("profile", string(name));
        put(description.get(), "data", std::move(result));
        return description;
    }
    if (op == "apply_" + name + "_profile") {
        put(result.get(), "profile", string(name));
        if (!level.empty())
            put(result.get(), "level", string(level));
        else if (kernel == "llvm") {
            put(result.get(), "typed", boolean(true));
            set_default(result.get(), "named_types", object());
        } else if (kernel == "mlir") {
            set_default(result.get(), "dialects", array());
            set_default(result.get(), "regions", array());
        } else if (kernel == "oop") {
            set_default(result.get(), "classes", array());
            set_default(result.get(), "vtables", array());
        } else if (kernel == "qbe") {
            put(result.get(), "minimal", boolean(true));
        }
        return wrapped("module", std::move(result));
    }
    if (!level.empty() && op == "project_" + name) {
        auto projection = wrapped("module", std::move(result));
        put(projection.get(), "projected", string(name));
        return projection;
    }
    if (kernel == "llvm" && op == "emit_typed_syntax") {
        auto lines = array();
        for (const auto *function : items(get(result.get(), "functions"))) {
            if (function->kind != MLVM_K_OBJECT)
                throw std::invalid_argument("LLVM profile functions must be objects");
            auto type = text(get(function, "type"), "void");
            auto name = text(get(function, "name"), "fn");
            push(lines.get(), string("define " + std::string(type) + " @" + std::string(name) + "()"));
        }
        return wrapped("syntax", std::move(lines));
    }
    if (kernel == "mlir" && op == "add_dialect") {
        if (const auto *dialect = get(payload, "dialect"); present(dialect))
            append_field(result.get(), "dialects", clone(dialect));
        return wrapped("module", std::move(result));
    }
    if (kernel == "mlir" && op == "lower_region") {
        auto lowered = wrapped("module", std::move(result));
        put(lowered.get(), "region_lowered", boolean(true));
        return lowered;
    }
    if (kernel == "oop" && op == "lower_method_dispatch") {
        put(result.get(), "dispatch", string("vtable"));
        return wrapped("module", std::move(result));
    }
    if (kernel == "oop" && op == "lower_vtable") {
        set_default(result.get(), "vtables", array());
        return wrapped("module", std::move(result));
    }
    if (kernel == "qbe" && op == "emit_qbe_ir") {
        const auto *module_name = get(result.get(), "name");
        const auto *functions = get(result.get(), "functions");
        auto qbe = wrapped("module", module_name ? clone(module_name) : string("module"));
        put(qbe.get(), "functions", functions ? clone(functions) : array());
        return wrapped("qbe", std::move(qbe));
    }
    return {};
}

Value langsys_result(const char *kernel_name, std::string_view op, const mlvm_k_value *value)
{
    const auto *entry = mlvm_catalog_find(kernel_name);
    auto payload = wrapped("data", clone(value));
    auto options = wrapped("operation", string(op));
    mlvm_k_value *raw_metadata = nullptr;
    mlvm_kernel kernel{};
    if (!mlvm_catalog_kernel(entry, nullptr, nullptr, &kernel, &raw_metadata))
        throw std::bad_alloc();
    const Value metadata(raw_metadata);
    const auto result = owned(mlvm_kernel_run(&kernel, payload.get(), options.get()));
    return clone(get(result.get(), "result"));
}

Value build_cfg(const mlvm_k_value *value)
{
    const auto entry = text(get(value, "entry"), "entry");
    const auto functions = items(get(value, "functions"));
    std::vector<std::string_view> names;
    std::unordered_map<std::string_view, size_t> indices;
    std::vector<std::vector<std::string_view>> adjacency;
    const auto add_node = [&](std::string_view name) {
        const auto [it, inserted] = indices.try_emplace(name, names.size());
        if (inserted) {
            names.push_back(name);
            adjacency.emplace_back();
        }
        return it->second;
    };
    for (const auto *function : functions)
        for (const auto *block : items(get(function, "blocks")))
            add_node(text(get(block, "name"), entry));
    for (const auto *function : functions)
        for (const auto *block : items(get(function, "blocks"))) {
            const auto from = indices.at(text(get(block, "name"), entry));
            for (const auto *successor : items(get(block, "successors"))) {
                if (successor->kind != MLVM_K_STRING)
                    throw std::invalid_argument("CFG successor names must be strings");
                const auto to = text(successor);
                add_node(to);
                auto &outgoing = adjacency[from];
                if (std::ranges::find(outgoing, to) == outgoing.end())
                    outgoing.push_back(to);
            }
        }
    auto nodes = array();
    auto edges = array();
    for (size_t i = 0; i < names.size(); ++i) {
        push(nodes.get(), string(names[i]));
        for (const auto to : adjacency[i])
            push(edges.get(), strings({names[i], to}));
    }
    auto cfg = wrapped("nodes", std::move(nodes));
    put(cfg.get(), "edges", std::move(edges));
    put(cfg.get(), "entry", string(entry));
    return cfg;
}

Value cfg_builder(std::string_view op, const mlvm_k_value *value, const mlvm_k_value *payload)
{
    if (op == "build_cfg")
        return build_cfg(value);
    if (op == "split_blocks") {
        auto result = wrapped("nodes", to_array(get(value, "blocks")));
        put(result.get(), "split", boolean(true));
        return result;
    }
    if (op == "compute_terminators") {
        auto terminators = array();
        for (const auto *function : items(get(value, "functions")))
            for (const auto *block : items(get(function, "blocks")))
                if (const auto *term = get(block, "terminator"); present(term))
                    push(terminators.get(), clone(term));
        return wrapped("terminators", std::move(terminators));
    }
    if (op == "add_edge") {
        auto result = module(value);
        const auto *from = get(payload, "from");
        const auto *to = get(payload, "to");
        const bool added = present(from) && present(to);
        if (added) {
            auto edge = array();
            push(edge.get(), clone(from));
            push(edge.get(), clone(to));
            append_field(result.get(), "explicit_edges", std::move(edge));
        }
        auto response = wrapped("module", std::move(result));
        put(response.get(), "added", boolean(added));
        return response;
    }
    return {};
}

Value ssa_builder(std::string_view op, const mlvm_k_value *value, const mlvm_k_value *payload)
{
    if (op == "build_ssa") {
        const auto cfg = build_cfg(value);
        auto result = wrapped("nodes", clone(get(cfg.get(), "nodes")));
        put(result.get(), "entry", clone(get(cfg.get(), "entry")));
        put(result.get(), "langsys", langsys_result("langsys.ir.ssa_builder", op, value));
        return result;
    }
    if (op == "insert_phi") {
        auto result = module(value);
        if (const auto *phi = get(payload, "phi"); present(phi))
            append_field(result.get(), "phis", clone(phi));
        return wrapped("module", std::move(result));
    }
    if (op == "rename_values" || op == "destructure_ssa") {
        auto result = wrapped("module", module(value));
        put(result.get(), op == "rename_values" ? "renamed" : "destructured", boolean(true));
        return result;
    }
    return {};
}

Value phi_builder(std::string_view op, const mlvm_k_value *value, const mlvm_k_value *payload)
{
    if (op != "insert_phi_nodes" && op != "prune_phis" && op != "canonicalize_phis" &&
        op != "lower_phi_to_copies")
        return {};
    auto result = module(value);
    size_t pruned = 0;
    size_t lowered = 0;
    for (auto *function : records(result.get(), "functions"))
        for (auto *block : records(function, "blocks")) {
            if (op == "canonicalize_phis") {
                for (auto *instruction : records(block, "instructions"))
                    if (text(get(instruction, "op")) == "phi")
                        put(instruction, "operands", to_array(get(instruction, "operands")));
                continue;
            }
            auto instructions = array();
            if (op == "insert_phi_nodes") {
                const auto predecessors = to_array(get(block, "predecessors"));
                if (predecessors->as.array.len < 2)
                    continue;
                auto phi = wrapped("op", string("phi"));
                const auto *variable = get(payload, "variable");
                put(phi.get(), "result", variable ? clone(variable) : string("%v"));
                put(phi.get(), "operands", clone(predecessors.get()));
                push(instructions.get(), std::move(phi));
            }
            for (const auto *instruction : items(get(block, "instructions"))) {
                const bool phi = text(get(instruction, "op")) == "phi";
                if (op == "prune_phis" && phi && !truthy(get(instruction, "operands"))) {
                    ++pruned;
                    continue;
                }
                if (op != "lower_phi_to_copies" || !phi)
                    push(instructions.get(), clone(instruction));
            }
            put(block, "instructions", std::move(instructions));
            ++lowered;
        }
    auto response = wrapped("module", std::move(result));
    if (op == "prune_phis")
        put(response.get(), "pruned", integer(pruned));
    else if (op == "lower_phi_to_copies")
        put(response.get(), "lowered_blocks", integer(lowered));
    return response;
}

Value lower_memory(std::string_view op, const mlvm_k_value *value)
{
    if (op == "lower_alloca") {
        auto result = module(value);
        for (auto *function : records(result.get(), "functions"))
            for (auto *block : records(function, "blocks"))
                for (auto *instruction : records(block, "instructions")) {
                    const auto opcode = text(get(instruction, "op"));
                    if (opcode == "alloca" || opcode == "alloc")
                        put(instruction, "op", string("stack_slot"));
                }
        return wrapped("module", std::move(result));
    }
    if (op == "insert_loads" || op == "insert_stores") {
        auto result = wrapped("module", module(value));
        put(result.get(), op == "insert_loads" ? "loads_inserted" : "stores_inserted", boolean(true));
        return result;
    }
    if (op == "scalar_replacement") {
        auto result = wrapped("module", module(value));
        put(result.get(), "langsys", langsys_result("langsys.memory.allocator", "select_allocator", value));
        put(result.get(), "scalar_replaced", boolean(true));
        return result;
    }
    return {};
}

Value semantic_bridge(std::string_view op, const mlvm_k_value *value, const mlvm_k_value *payload)
{
    if (op == "infer_types") {
        auto result = wrapped("types", array());
        const auto *expr = get(payload, "expr");
        if (present(expr) && expr->kind != MLVM_K_OBJECT) {
            put(result.get(), "deferred", boolean(true));
            put(result.get(), "reason", string(std::string("Unknown expression form: ") + mlvm_k_type(expr)));
        } else {
            put(result.get(), "advertisement",
                langsys_advertisement("langsys.analyzer.type_inference", "analyzer",
                                      {"infer_types", "hindley_milner"}, {"ast"},
                                      {"types", "type-schemes"}));
        }
        return result;
    }
    if (op == "bind_symbols") {
        auto result = mapping(value);
        set_default(result.get(), "symbol_table", object());
        auto *table = get(result.get(), "symbol_table");
        if (table->kind != MLVM_K_OBJECT)
            throw std::invalid_argument("symbol_table must be an object");
        set_default(table, "bindings", array());
        return wrapped("module", std::move(result));
    }
    if (op == "lower_calls") {
        auto result = mapping(value);
        put(result.get(), "lowered_calls", boolean(true));
        return wrapped("module", std::move(result));
    }
    if (op == "emit_constraints") {
        auto result = mapping(value);
        set_default(result.get(), "constraints", array());
        auto constraints = clone(get(result.get(), "constraints"));
        auto response = wrapped("module", std::move(result));
        put(response.get(), "constraints", std::move(constraints));
        return response;
    }
    return {};
}

Value closure_lowering(std::string_view op, const mlvm_k_value *value)
{
    if (op == "emit_trampoline")
        return wrapped("trampoline",
                       langsys_result("langsys.generator.trampoline", "emit_closure_trampoline", value));
    if (op == "describe_closure_layout") {
        auto result = wrapped("data", mapping(value));
        put(result.get(), "layout", string("closure"));
        return result;
    }
    if (op == "lower_closure" || op == "bind_environment") {
        auto result = wrapped("module", mapping(value));
        put(result.get(), op == "lower_closure" ? "closure_lowered" : "environment_bound", boolean(true));
        return result;
    }
    return {};
}

Value exception_builder(std::string_view op, const mlvm_k_value *value)
{
    if (op == "build_exception_table")
        return wrapped("table", langsys_result("langsys.generator.exception_table", "emit_lsda", value));
    if (op == "describe_unwind") {
        auto result = wrapped("data", mapping(value));
        put(result.get(), "unwind", boolean(true));
        return result;
    }
    if (op == "emit_landing_pads" || op == "lower_throw") {
        auto result = wrapped("module", mapping(value));
        if (op == "emit_landing_pads")
            put(result.get(), "landing_pads", array());
        else
            put(result.get(), "lowered_throw", boolean(true));
        return result;
    }
    return {};
}

} // namespace

Value lowering(std::string_view kernel, std::string_view op, const mlvm_k_value *payload,
               const mlvm_k_value *options)
{
    constexpr std::string_view prefix = "ilkern.lowering.";
    constexpr std::string_view profiles = "ilkern.profiles.";
    if (kernel.starts_with(profiles))
        return profile(kernel.substr(profiles.size()), op, data(payload), payload, options);
    if (!kernel.starts_with(prefix))
        return {};
    kernel.remove_prefix(prefix.size());
    const auto *value = data(payload);
    if (kernel == "ast_importer")
        return ast_import(op, value, payload);
    if (kernel == "hir_builder" || kernel == "mir_builder" || kernel == "lir_builder")
        return build(kernel, op, value, payload);
    value = unwrap(value, "module");
    if (kernel == "cfg_builder")
        return cfg_builder(op, value, payload);
    if (kernel == "ssa_builder")
        return ssa_builder(op, value, payload);
    if (kernel == "phi_builder")
        return phi_builder(op, value, payload);
    if (kernel == "memory_model")
        return lower_memory(op, value);
    if (kernel == "semantic_bridge")
        return semantic_bridge(op, value, payload);
    if (kernel == "closure_lowering")
        return closure_lowering(op, value);
    if (kernel == "exception_builder")
        return exception_builder(op, value);
    if (kernel == "codegen_bridge" && op == "emit_object") {
        auto result = wrapped("object", mapping(value));
        put(result.get(), "emitted", boolean(true));
        return result;
    }
    return {};
}

} // namespace mlvm::ilkern::detail
