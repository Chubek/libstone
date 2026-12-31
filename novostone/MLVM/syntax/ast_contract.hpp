#pragma once

#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <variant>

namespace mlvm::ilkern::detail::frontend_contract {

using Node = const mlvm_k_value *;

inline bool kind(Node value, mlvm_k_kind expected)
{
    return value && value->kind == expected;
}

inline Node field(Node source, Node payload, std::string_view key)
{
    const auto value = get(source, key);
    return value ? value : get(payload, key);
}

inline std::vector<Node> sequence(Node value, std::string_view label)
{
    if (value && !kind(value, MLVM_K_ARRAY))
        throw std::invalid_argument(std::string(label) + " must be an array");
    return items(value);
}

inline bool flag(Node value, std::string_view label, bool default_value = false)
{
    if (!value)
        return default_value;
    if (!kind(value, MLVM_K_BOOL))
        throw std::invalid_argument(std::string(label) + " must be a boolean");
    return value->as.boolean;
}

struct AstField {
    std::string_view name;
    bool required;
    bool many;
    bool child;
    Node default_value;
};

struct AstSpec {
    bool allow_extra;
    std::vector<AstField> fields;
};

inline std::string_view schema_name(Node value, std::string_view label)
{
    const auto name = text(value);
    const auto begin = name.find_first_not_of(" \t\r\n\v\f");
    if (begin == name.npos)
        throw std::invalid_argument(std::string(label) + " must be a nonempty string");
    return name.substr(begin, name.find_last_not_of(" \t\r\n\v\f") - begin + 1);
}

class AstSchema {
public:
    explicit AstSchema(Node specs)
    {
        for (const auto spec : sequence(specs, "specs")) {
            const auto name = schema_name(get(spec, "kind"), "spec kind");
            AstSpec info{flag(get(spec, "allow_extra"), "allow_extra"), {}};
            std::set<std::string_view> names;
            for (auto item : sequence(get(spec, "fields"), "spec fields")) {
                const auto field_name = schema_name(get(item, "name"), "field name");
                if (field_name == "kind" || !names.insert(field_name).second)
                    throw std::invalid_argument("duplicate or reserved AST field name: " + std::string(field_name));
                info.fields.push_back({field_name, flag(get(item, "required"), "required", true),
                                       flag(get(item, "many"), "many"), flag(get(item, "child"), "child"),
                                       get(item, "default")});
            }
            if (!specs_.emplace(name, std::move(info)).second)
                throw std::invalid_argument("duplicate AST node kind: " + std::string(name));
        }
    }

    Value describe() const
    {
        auto value = object();
        auto kinds = object();
        for (const auto &[name, spec] : specs_) {
            auto fields = array();
            for (const auto &field : spec.fields) {
                auto item = object();
                put(item.get(), "name", string(field.name));
                put(item.get(), "required", boolean(field.required));
                put(item.get(), "many", boolean(field.many));
                put(item.get(), "child", boolean(field.child));
                put(item.get(), "has_default", boolean(field.default_value));
                push(fields.get(), std::move(item));
            }
            auto description = object();
            put(description.get(), "allow_extra", boolean(spec.allow_extra));
            put(description.get(), "fields", std::move(fields));
            put(kinds.get(), name, std::move(description));
        }
        put(value.get(), "kinds", std::move(kinds));
        return value;
    }

    Value build(std::string_view name, Node values) const
    {
        if (values && !kind(values, MLVM_K_OBJECT))
            throw std::invalid_argument("AST values must be an object");
        const auto spec = specs_.find(name);
        if (spec == specs_.end())
            throw std::invalid_argument("unknown AST node kind: " + std::string(name));
        auto node = values ? clone(values) : object();
        if (get(node.get(), "kind"))
            throw std::invalid_argument("AST values cannot set the node kind");
        put(node.get(), "kind", string(name));
        for (const auto &field : spec->second.fields)
            if (!get(node.get(), field.name) && field.default_value)
                put(node.get(), field.name, clone(field.default_value));
        const auto diagnostics = validate(node.get());
        if (diagnostics->as.array.len)
            throw std::invalid_argument(std::string(text(get(diagnostics->as.array.items[0], "message"))));
        return node;
    }

    Value validate(Node root) const
    {
        auto diagnostics = array();
        Path path;
        size_t visited = 0;
        walk(root, path, diagnostics.get(), visited);
        return diagnostics;
    }

private:
    using Path = std::vector<std::variant<std::string_view, size_t>>;
    std::map<std::string_view, AstSpec> specs_;

    static void report(mlvm_k_value *diagnostics, const Path &path,
                       std::string_view code, std::string_view message)
    {
        auto entry = object();
        auto location = array();
        for (const auto &component : path) {
            if (const auto *name = std::get_if<std::string_view>(&component))
                push(location.get(), string(*name));
            else
                push(location.get(), integer(std::get<size_t>(component)));
        }
        put(entry.get(), "severity", string("error"));
        put(entry.get(), "code", string(code));
        put(entry.get(), "message", string(message));
        put(entry.get(), "path", std::move(location));
        push(diagnostics, std::move(entry));
    }

    void walk(Node node, Path &path, mlvm_k_value *diagnostics, size_t &visited) const
    {
        if (path.size() > 128 || ++visited > 100000)
            throw std::invalid_argument("AST exceeds the supported depth or node count");
        if (!kind(node, MLVM_K_OBJECT)) {
            report(diagnostics, path, "ast.not-node", "expected an AST node object");
            return;
        }
        const auto name = text(get(node, "kind"));
        const auto spec = specs_.find(name);
        if (name.empty()) {
            path.emplace_back(std::string_view("kind"));
            report(diagnostics, path, "ast.missing-kind", "AST node requires a string kind");
            path.pop_back();
            return;
        }
        if (spec == specs_.end()) {
            report(diagnostics, path, "ast.unknown-kind", "unknown AST node kind: " + std::string(name));
            return;
        }
        const auto &fields = spec->second.fields;
        if (!spec->second.allow_extra) {
            for (size_t i = 0; i < node->as.object.len; ++i) {
                const std::string_view key = node->as.object.keys[i];
                if (key == "kind" || std::ranges::find(fields, key, &AstField::name) != fields.end())
                    continue;
                path.emplace_back(key);
                report(diagnostics, path, "ast.extra-field", "unknown AST field: " + std::string(key));
                path.pop_back();
            }
        }
        for (const auto &field : fields) {
            path.emplace_back(field.name);
            const auto value = get(node, field.name);
            if (!value) {
                if (field.required && !field.default_value)
                    report(diagnostics, path, "ast.missing-field",
                           "missing required AST field: " + std::string(field.name));
            } else if (field.many) {
                if (!kind(value, MLVM_K_ARRAY)) {
                    report(diagnostics, path, "ast.expected-sequence", "AST field must be an array");
                } else if (field.child) {
                    for (size_t i = 0; i < value->as.array.len; ++i) {
                        const auto child = value->as.array.items[i];
                        if (kind(child, MLVM_K_NULL))
                            continue;
                        path.emplace_back(i);
                        walk(child, path, diagnostics, visited);
                        path.pop_back();
                    }
                }
            } else if (field.child && !kind(value, MLVM_K_NULL)) {
                walk(value, path, diagnostics, visited);
            }
            path.pop_back();
        }
    }
};

inline Value ast_schema(std::string_view operation, Node source, Node payload)
{
    AstSchema schema(field(source, payload, "specs"));
    auto output = object();
    auto result = object();
    put(result.get(), "status", string("ok"));
    put(result.get(), "diagnostics", array());
    if (operation == "describe_ast_schema") {
        put(result.get(), "operation", string("describe_schema"));
        put(result.get(), "value", schema.describe());
        put(output.get(), "schema", std::move(result));
    } else if (operation == "build_ast_node") {
        const auto name = schema_name(field(source, payload, "kind"), "kind");
        put(result.get(), "operation", string("build_node"));
        put(result.get(), "value", schema.build(name, field(source, payload, "values")));
        put(output.get(), "ast", std::move(result));
    } else if (operation == "validate_ast_for_il") {
        const auto requested = field(source, payload, "ast");
        const auto ast = requested ? requested : source;
        auto diagnostics = schema.validate(ast);
        const bool valid = !diagnostics->as.array.len;
        auto validation = object();
        put(validation.get(), "diagnostics", std::move(diagnostics));
        put(result.get(), "operation", string("validate_ast"));
        put(result.get(), "value", std::move(validation));
        put(output.get(), "validation", std::move(result));
        auto seed = module(nullptr);
        put(seed.get(), "source_ast", clone(ast));
        auto metadata = object();
        put(metadata.get(), "frontend_schema_validated", boolean(valid));
        put(seed.get(), "metadata", std::move(metadata));
        put(output.get(), "il_seed", std::move(seed));
    } else {
        return {};
    }
    return output;
}

class SyntaxValidator {
public:
    Value validate(Node root)
    {
        walk(root, false, false, 0);
        auto value = object();
        put(value.get(), "valid", boolean(errors_ == 0));
        put(value.get(), "diagnostics", std::move(diagnostics_));
        put(value.get(), "error_count", integer(errors_));
        put(value.get(), "warning_count", integer(warnings_));
        return value;
    }

private:
    Value diagnostics_ = array();
    size_t errors_ = 0;
    size_t warnings_ = 0;

    static std::string_view node_kind(Node value)
    {
        return text(get(value, "kind"), text(get(value, "type"), "<unknown>"));
    }

    void report(std::string_view code, std::string_view message, std::string_view name, Node span,
                bool warning = false)
    {
        auto entry = object();
        put(entry.get(), "severity", string(warning ? "warning" : "error"));
        put(entry.get(), "code", string(code));
        put(entry.get(), "message", string(message));
        put(entry.get(), "node_kind", string(name));
        put(entry.get(), "span", clone(span));
        push(diagnostics_.get(), std::move(entry));
        ++(warning ? warnings_ : errors_);
    }

    void walk(Node node, bool in_function, bool in_loop, unsigned depth)
    {
        if (depth > 64)
            throw std::invalid_argument("syntax tree exceeds maximum depth");
        if (kind(node, MLVM_K_ARRAY)) {
            for (auto child : items(node))
                walk(child, in_function, in_loop, depth + 1);
            return;
        }
        if (!kind(node, MLVM_K_OBJECT))
            return;
        const auto name = node_kind(node);
        const auto span = get(node, "span");
        if (name == "Function" || name == "Lambda") {
            in_function = true;
            in_loop = false;
            std::set<std::string_view> params;
            for (auto param : sequence(get(node, "params"), "parameters")) {
                const auto id = text(param, text(get(param, "name")));
                if (!id.empty() && !params.insert(id).second)
                    report("S002", "duplicate parameter name: " + std::string(id), name, span);
            }
        } else if (name == "While" || name == "For") {
            in_loop = true;
        } else if (name == "Return" && !in_function) {
            report("S003", "'return' statement outside function definition", name, span);
        } else if (name == "Break" && !in_loop) {
            report("S004", "'break' statement outside loop context", name, span);
        } else if (name == "Continue" && !in_loop) {
            report("S005", "'continue' statement outside loop context", name, span);
        } else if (name == "Match") {
            const auto arms = sequence(get(node, "arms"), "match arms");
            if (arms.empty())
                report("S006", "match statement has no case arms", name, span, true);
            bool wildcard = false;
            for (auto arm : arms) {
                if (wildcard)
                    report("S007", "unreachable match arm after wildcard", name, get(arm, "span"), true);
                const auto pattern = get(arm, "pattern");
                const auto pattern_kind = node_kind(pattern ? pattern : arm);
                wildcard |= pattern_kind == "Wildcard" || pattern_kind == "Default";
            }
        }
        std::vector<Node> children;
        for (size_t i = 0; i < node->as.object.len; ++i) {
            const std::string_view key = node->as.object.keys[i];
            const auto child = node->as.object.values[i];
            if (key == "kind" || key == "type" || key == "name" || key == "span" || key == "op")
                continue;
            if (kind(child, MLVM_K_OBJECT) || kind(child, MLVM_K_ARRAY))
                children.push_back(child);
        }
        const auto check_arity = [&](size_t expected) {
            const auto list = get(node, "children");
            const auto actual = kind(list, MLVM_K_ARRAY) ? list->as.array.len : children.size();
            if (actual != expected)
                report("S001", "expected " + std::to_string(expected) + " children, found " +
                               std::to_string(actual), name, span);
        };
        if (name == "BinOp" || name == "Assign")
            check_arity(2);
        if (name == "UnaryOp")
            check_arity(1);
        if (name == "If")
            check_arity(3);
        for (const auto child : children)
            walk(child, in_function, in_loop, depth + 1);
    }
};

} // namespace mlvm::ilkern::detail::frontend_contract
