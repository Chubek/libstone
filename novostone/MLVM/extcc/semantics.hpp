#ifndef MLVM_EXTCC_SEMANTICS_HPP
#define MLVM_EXTCC_SEMANTICS_HPP

#include "syntax_tree.hpp"

namespace mlvm::ilkern::detail::records {

struct SemanticRule {
    std::map<std::string_view, mlvm_k_kind> required;
    std::set<std::string_view> inherited;
    std::set<std::string_view> effects;
    bool effects_declared = false;
};

inline std::set<std::string_view> semantic_names(Node input, std::string_view key)
{
    std::set<std::string_view> result;
    if (const auto *value = get(input, key))
        for (auto item : sequence(value, key))
            if (!result.insert(name(item, key)).second)
                throw std::invalid_argument("duplicate name in " + std::string(key));
    return result;
}

using SemanticKey = std::pair<std::string_view, std::string_view>;
using SemanticRules = std::map<SemanticKey, SemanticRule>;

inline SemanticKey semantic_key(Node node)
{
    const auto *extension = get(node, "extension");
    const auto owner = extension ? name(extension, "extension") : "base";
    return {owner, name(get(node, "kind"), "node kind")};
}

inline SemanticRules semantic_rules(Node input)
{
    SemanticRules result;
    for (auto entry : sequence(input, "semantic rules", 256)) {
        SemanticRule rule;
        if (const auto *required = get(entry, "required_attributes")) {
            require(required, MLVM_K_OBJECT, "semantic attribute types");
            if (required->as.object.len > 128)
                throw std::invalid_argument("too many required attributes");
            for (size_t i = 0; i < required->as.object.len; ++i)
                rule.required.emplace(required->as.object.keys[i],
                    attribute_type(name(required->as.object.values[i], "attribute type")));
        }
        rule.inherited = semantic_names(entry, "inherited_attributes");
        rule.effects = semantic_names(entry, "effects");
        rule.effects_declared = get(entry, "effects") != nullptr;
        for (auto effect : rule.effects)
            if (effect != "read" && effect != "write" && effect != "call" &&
                effect != "throw" && effect != "allocate" && effect != "synchronize")
                throw std::invalid_argument("unknown extension effect: " + std::string(effect));
        if (!result.emplace(semantic_key(entry), std::move(rule)).second)
            throw std::invalid_argument("duplicate extension semantic rule");
    }
    return result;
}

template<typename Visitor>
void semantic_walk(Node tree, size_t depth, size_t &count, Visitor &visitor)
{
    if (depth >= tree_depth_limit || ++count > record_limit)
        throw std::invalid_argument("semantic tree exceeds supported bounds");
    semantic_key(tree);
    visitor(tree, true, depth, count - 1);
    if (const auto *children = get(tree, "children"))
        for (auto child : sequence(children, "AST children", 64))
            semantic_walk(child, depth + 1, count, visitor);
    visitor(tree, false, depth, count - 1);
}

inline void semantic_problem(mlvm_k_value *diagnostics, size_t position, std::string_view code,
                             std::string_view detail)
{
    auto diagnostic = wrap("code", string(code));
    put(diagnostic.get(), "node", integer(position));
    put(diagnostic.get(), "detail", string(detail));
    push(diagnostics, std::move(diagnostic));
}

inline void check_rule(const SemanticRules &rules, Node node, size_t position, mlvm_k_value *diagnostics)
{
    const auto key = semantic_key(node);
    const auto rule = rules.find(key);
    if (rule == rules.end()) {
        if (key.first != "base")
            semantic_problem(diagnostics, position, "missing-extension-rule", key.second);
        return;
    }
    const auto *attributes = get(node, "attributes");
    if (attributes)
        require(attributes, MLVM_K_OBJECT, "node attributes");
    for (const auto &[name, type] : rule->second.required) {
        const auto *attribute = get(attributes, name);
        if (!attribute || attribute->kind != type)
            semantic_problem(diagnostics, position, "invalid-extension-attribute", name);
    }
}

inline void propagate_semantics(const SemanticRules &rules, mlvm_k_value *node, Node parent,
                                size_t depth, size_t &count)
{
    if (depth >= tree_depth_limit || ++count > record_limit)
        throw std::invalid_argument("semantic tree exceeds supported bounds");
    const auto key = semantic_key(node);
    const auto rule = rules.find(key);
    if (rule == rules.end() && key.first != "base")
        throw std::invalid_argument("cannot propagate unregistered extension attributes");
    auto *attributes = get(node, "attributes");
    if (attributes)
        require(attributes, MLVM_K_OBJECT, "node attributes");
    if (rule != rules.end()) {
        for (auto name : rule->second.inherited) {
            const auto *inherited = get(parent, name);
            if (!get(attributes, name) && inherited) {
                if (!attributes) {
                    put(node, "attributes", object());
                    attributes = get(node, "attributes");
                }
                put(attributes, name, clone(inherited));
            }
        }
    }
    if (auto *children = get(node, "children")) {
        sequence(children, "AST children", 64);
        for (size_t i = 0; i < children->as.array.len; ++i)
            propagate_semantics(rules, children->as.array.items[i], attributes, depth + 1, count);
    }
}

inline Value semantic_operations(std::string_view operation, Node source)
{
    if (operation == "check_reachability") {
        const auto *input = require(get(source, "module"), MLVM_K_OBJECT, "IL module");
        for (auto function : sequence(get(input, "functions"), "IL functions"))
            sequence(get(function, "blocks"), "function blocks");
        auto module = wrap("data", clone(input));
        return analysis("ilkern.verify.ir_verifier", "check_reachability", module.get(), nullptr);
    }
    if (operation == "register_semantic_rule") {
        auto registry = clone(get(source, "rules"));
        push(registry.get(), clone(require(get(source, "rule"), MLVM_K_OBJECT, "semantic rule")));
        semantic_rules(registry.get());
        return wrap("rules", std::move(registry));
    }
    const bool checks = operation == "dispatch_extension_check" || operation == "emit_semantic_diagnostics";
    const bool symbols = operation == "build_symbol_table" || operation == "check_def_before_use" ||
        operation == "emit_semantic_diagnostics";
    const bool effects = operation == "analyze_side_effects";
    const bool propagation = operation == "propagate_attributes";
    if (!checks && !symbols && !effects && !propagation)
        return {};
    const auto rules = checks || effects || propagation ? semantic_rules(get(source, "rules")) : SemanticRules{};
    const auto *tree = get(source, "tree");
    size_t count = 0;
    if (propagation) {
        auto output = clone(tree);
        propagate_semantics(rules, output.get(), nullptr, 0, count);
        return wrap("tree", std::move(output));
    }
    auto diagnostics = array();
    auto declarations = array();
    std::set<std::string_view> observed_effects;
    std::vector<std::set<std::string_view>> visible{semantic_names(source, "base_symbols")};
    bool unknown_effects = false;
    auto visit = [&](Node node, bool entering, size_t depth, size_t position) {
        const auto *scope = get(node, "scope");
        const bool closed_scope = symbols && scope && flag(scope, "lexical scope");
        if (!entering) {
            if (closed_scope)
                visible.pop_back();
            return;
        }
        if (checks)
            check_rule(rules, node, position, diagnostics.get());
        if (effects) {
            const auto found = rules.find(semantic_key(node));
            if (found != rules.end() && found->second.effects_declared)
                observed_effects.insert(found->second.effects.begin(), found->second.effects.end());
            else
                unknown_effects = true;
        }
        if (!symbols)
            return;
        if (closed_scope)
            visible.emplace_back();
        for (auto use : semantic_names(node, "uses")) {
            bool defined = false;
            for (const auto &scope : visible)
                defined |= scope.contains(use);
            if (!defined)
                semantic_problem(diagnostics.get(), position, "use-before-definition", use);
        }
        for (auto definition : semantic_names(node, "defines")) {
            if (!visible.back().insert(definition).second) {
                semantic_problem(diagnostics.get(), position, "duplicate-definition", definition);
                continue;
            }
            auto declaration = wrap("name", string(definition));
            put(declaration.get(), "node", integer(position));
            put(declaration.get(), "depth", integer(depth));
            push(declarations.get(), std::move(declaration));
        }
    };
    semantic_walk(tree, 0, count, visit);
    if (effects) {
        auto names = array();
        for (auto effect : observed_effects)
            push(names.get(), string(effect));
        auto result = wrap("effects", std::move(names));
        put(result.get(), "unknown", boolean(unknown_effects));
        return result;
    }
    auto result = wrap("valid", boolean(diagnostics->as.array.len == 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    if (operation == "build_symbol_table")
        put(result.get(), "symbols", std::move(declarations));
    return result;
}

} // namespace mlvm::ilkern::detail::records

#endif
