#ifndef MLVM_EXTCC_TYPE_RULES_HPP
#define MLVM_EXTCC_TYPE_RULES_HPP

#include "dependency_graph.hpp"

namespace mlvm::ilkern::detail::records {

struct TypeTerm {
    std::string_view symbol;
    enum Kind { atom, variable, constructor } kind;
    std::vector<TypeTerm> arguments;
};

inline TypeTerm read_type(Node input, size_t depth = 0)
{
    if (depth >= 32)
        throw std::invalid_argument("type term is too deeply nested");
    if (input && input->kind == MLVM_K_STRING)
        return {name(input, "type name"), TypeTerm::atom, {}};
    require(input, MLVM_K_OBJECT, "type term");
    if (const auto *variable = get(input, "var")) {
        if (get(input, "constructor") || get(input, "arguments"))
            throw std::invalid_argument("a type variable cannot have a constructor");
        return {name(variable, "type variable"), TypeTerm::variable, {}};
    }
    TypeTerm type{name(get(input, "constructor"), "type constructor"), TypeTerm::constructor, {}};
    for (auto argument : sequence(get(input, "arguments"), "type arguments", 32))
        type.arguments.push_back(read_type(argument, depth + 1));
    return type;
}

using Substitutions = std::map<std::string_view, TypeTerm>;

inline const TypeTerm &dereference(const TypeTerm &term, const Substitutions &substitutions)
{
    const TypeTerm *current = &term;
    while (current->kind == TypeTerm::variable) {
        const auto found = substitutions.find(current->symbol);
        if (found == substitutions.end())
            break;
        current = &found->second;
    }
    return *current;
}

inline void type_budget(size_t &budget, size_t depth)
{
    if (!budget || depth >= 64)
        throw std::invalid_argument("type resolution exceeds supported bounds");
    --budget;
}

inline bool contains_type_variable(const TypeTerm &candidate, std::string_view variable,
                                   const Substitutions &substitutions, size_t &budget, size_t depth = 0)
{
    type_budget(budget, depth);
    const auto &term = dereference(candidate, substitutions);
    if (term.kind == TypeTerm::variable)
        return term.symbol == variable;
    for (const auto &argument : term.arguments)
        if (contains_type_variable(argument, variable, substitutions, budget, depth + 1))
            return true;
    return false;
}

inline bool unify_types(const TypeTerm &first, const TypeTerm &second, Substitutions &substitutions,
                        size_t &budget, size_t depth = 0)
{
    type_budget(budget, depth);
    const auto &left = dereference(first, substitutions);
    const auto &right = dereference(second, substitutions);
    if (left.kind == right.kind && left.symbol == right.symbol && left.arguments.empty() && right.arguments.empty())
        return true;
    if (left.kind == TypeTerm::variable) {
        if (contains_type_variable(right, left.symbol, substitutions, budget))
            return false;
        substitutions.emplace(left.symbol, right);
        return true;
    }
    if (right.kind == TypeTerm::variable)
        return unify_types(right, left, substitutions, budget, depth + 1);
    if (left.kind != right.kind || left.symbol != right.symbol || left.arguments.size() != right.arguments.size())
        return false;
    for (size_t i = 0; i < left.arguments.size(); ++i)
        if (!unify_types(left.arguments[i], right.arguments[i], substitutions, budget, depth + 1))
            return false;
    return true;
}

inline Value write_type(const TypeTerm &input, const Substitutions &substitutions, size_t &budget, size_t depth = 0)
{
    type_budget(budget, depth);
    const auto &term = dereference(input, substitutions);
    if (term.kind == TypeTerm::atom)
        return string(term.symbol);
    if (term.kind == TypeTerm::variable)
        return wrap("var", string(term.symbol));
    auto arguments = array();
    for (const auto &argument : term.arguments)
        push(arguments.get(), write_type(argument, substitutions, budget, depth + 1));
    auto result = wrap("constructor", string(term.symbol));
    put(result.get(), "arguments", std::move(arguments));
    return result;
}

inline Value inferred_types(const Substitutions &substitutions, size_t &budget)
{
    auto bindings = object();
    for (const auto &[name, value] : substitutions)
        put(bindings.get(), name, write_type(value, substitutions, budget));
    return bindings;
}

inline void check_template(const TypeTerm &type, const std::set<std::string_view> &parameters)
{
    if (type.kind == TypeTerm::variable && !parameters.contains(type.symbol))
        throw std::invalid_argument("unknown type-template parameter: " + std::string(type.symbol));
    for (const auto &argument : type.arguments)
        check_template(argument, parameters);
}

inline Value resolve_type_rule(std::string_view operation, Node source)
{
    sequence(get(source, "rules"), "type rules", 128);
    auto registry = clone(get(source, "rules"));
    if (operation == "register_type_rule")
        push(registry.get(), clone(require(get(source, "rule"), MLVM_K_OBJECT, "type rule")));
    const auto id = operation == "resolve_type" ? name(get(source, "kind"), "node kind") : std::string_view{};
    std::set<std::string_view> kinds;
    Value resolved;
    size_t budget = 65536;
    for (auto rule : sequence(registry.get(), "type rules", 128)) {
        const auto kind = name(get(rule, "id"), "type rule id");
        if (!kinds.insert(kind).second)
            throw std::invalid_argument("duplicate type rule id: " + std::string(kind));
        const auto type = read_type(get(rule, "type"));
        const auto parameters = sequence(get(rule, "parameters"), "type parameters", 32);
        std::set<std::string_view> variables;
        for (auto parameter : parameters)
            if (!variables.insert(name(parameter, "type parameter")).second)
                throw std::invalid_argument("duplicate type parameter");
        check_template(type, variables);
        if (kind == id) {
            const auto arguments = sequence(get(source, "arguments"), "type arguments", 32);
            if (arguments.size() != parameters.size())
                throw std::invalid_argument("type rule argument count does not match");
            Substitutions substitutions;
            for (size_t i = 0; i < parameters.size(); ++i) {
                const auto argument = read_type(arguments[i]);
                check_template(argument, {});
                substitutions.emplace(text(parameters[i]), std::move(argument));
            }
            resolved = write_type(type, substitutions, budget);
        }
    }
    if (operation == "register_type_rule")
        return wrap("rules", std::move(registry));
    if (!resolved)
        throw std::invalid_argument("no type rule for " + std::string(id));
    return wrap("type", std::move(resolved));
}

inline Value subtype_relation(Node source)
{
    const DependencyGraph graph(source, "types", "supertypes");
    graph.require_acyclic();
    if (graph.names.size() > 256)
        throw std::invalid_argument("subtype closure supports at most 256 types");
    std::vector<std::set<size_t>> supertypes(graph.names.size());
    for (const auto &layer : graph.layers) {
        for (auto parent : layer) {
            for (auto child : graph.successors[parent]) {
                supertypes[child].insert(parent);
                supertypes[child].insert(supertypes[parent].begin(), supertypes[parent].end());
            }
        }
    }
    auto result = object();
    for (size_t i = 0; i < graph.names.size(); ++i)
        put(result.get(), graph.names[i], graph.ids(std::vector<size_t>(supertypes[i].begin(), supertypes[i].end())));
    return wrap("strict_supertypes", std::move(result));
}

inline Value type_operations(std::string_view operation, Node source)
{
    if (operation == "register_type_rule" || operation == "resolve_type")
        return resolve_type_rule(operation, source);
    if (operation == "compute_subtype_rel")
        return subtype_relation(source);
    if (operation != "check_extension_types" && operation != "unify_cross_extension" &&
        operation != "infer_extension_vars" && operation != "emit_type_diagnostics")
        return {};
    const bool direct = operation == "unify_cross_extension";
    const auto constraints = direct ? std::span(&source, size_t{1}) :
        sequence(get(source, "constraints"), "type constraints", 128);
    Substitutions substitutions;
    auto diagnostics = array();
    size_t budget = 65536;
    for (size_t index = 0; index < constraints.size(); ++index) {
        const auto *constraint = constraints[index];
        const auto left = read_type(get(constraint, "left"));
        const auto right = read_type(get(constraint, "right"));
        auto candidate = substitutions;
        if (unify_types(left, right, candidate, budget)) {
            substitutions = std::move(candidate);
        } else {
            auto diagnostic = wrap("code", string("type-mismatch"));
            put(diagnostic.get(), "constraint", integer(index));
            put(diagnostic.get(), "left", write_type(left, substitutions, budget));
            put(diagnostic.get(), "right", write_type(right, substitutions, budget));
            push(diagnostics.get(), std::move(diagnostic));
        }
    }
    auto result = wrap("compatible", boolean(diagnostics->as.array.len == 0));
    put(result.get(), "diagnostics", std::move(diagnostics));
    if (operation != "emit_type_diagnostics")
        put(result.get(), "bindings", inferred_types(substitutions, budget));
    return result;
}

} // namespace mlvm::ilkern::detail::records

#endif
