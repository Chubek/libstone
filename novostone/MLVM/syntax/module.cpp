#include "module.hpp"
#include "mlvm_syntax_grammar.hpp"

#include "tria_embed.h"

#include <memory>
#include <optional>
#include <unordered_map>

namespace mlvm::syntax {
namespace {

struct Captures {
    std::string_view source;
    const tr_node* nodes;

    std::string text(const tr_node& node) const {
        return std::string(source.substr(node.begin, node.end - node.begin));
    }

    std::vector<std::string> list(std::size_t parent, std::string_view rule) const {
        std::vector<std::string> values;
        for (auto i = parent + 1; i < nodes[parent].next; i = nodes[i].next) {
            if (nodes[i].name == rule) values.push_back(text(nodes[i]));
        }
        return values;
    }
};

std::vector<std::string> type_list(const Captures& captures, std::size_t parent) {
    for (auto i = parent + 1; i < captures.nodes[parent].next; i = captures.nodes[i].next) {
        if (std::string_view(captures.nodes[i].name) == "types")
            return captures.list(i, "type");
    }
    return {};
}

bool matches(const std::vector<std::string>& actual, mlvm_dialect_names expected) {
    if (actual.size() != expected.count) return false;
    for (std::size_t i = 0; i < expected.count; ++i) {
        if (actual[i] != expected.items[i]) return false;
    }
    return true;
}

Operation read_operation(const Captures& captures, std::size_t parent,
                         const mlvm_dialect_registry& registry,
                         std::unordered_map<std::string, std::string>& definitions) {
    const auto* nodes = captures.nodes;
    Operation op;
    op.offset = nodes[parent].begin;
    std::optional<std::size_t> signature;
    for (auto i = parent + 1; i < nodes[parent].next; i = nodes[i].next) {
        const std::string_view rule = nodes[i].name;
        if (rule == "qualified") op.name = captures.text(nodes[i]);
        else if (rule == "assignment") op.results = captures.list(i, "value");
        else if (rule == "values") op.operands = captures.list(i, "value");
        else if (rule == "literals") op.literals = captures.list(i, "literal");
        else if (rule == "signature") signature = i;
    }

    const auto* schema = mlvm_dialect_registry_find_operation(&registry, op.name.c_str());
    if (!schema) throw ParseError(op.offset, "unknown operation: " + op.name);
    if (schema->regions || schema->successors)
        throw ParseError(op.offset, "regions and successors are not supported: " + op.name);
    if (op.results.size() != schema->results.count)
        throw ParseError(op.offset, "result count mismatch: " + op.name);
    for (const auto& operand : op.operands) {
        const auto definition = definitions.find(operand);
        if (definition == definitions.end()) throw ParseError(op.offset, "undefined value: " + operand);
        op.operand_types.push_back(definition->second);
    }
    if (!matches(op.operand_types, schema->operands))
        throw ParseError(op.offset, "operand signature mismatch: " + op.name);
    for (std::size_t i = 0; i < schema->results.count; ++i)
        op.result_types.emplace_back(schema->results.items[i]);

    if (signature) {
        std::vector<std::vector<std::string>> types;
        for (auto i = *signature + 1; i < nodes[*signature].next; i = nodes[i].next) {
            if (std::string_view(nodes[i].name) == "type_list")
                types.push_back(type_list(captures, i));
        }
        if (types.size() != 2 || types[0] != op.operand_types || types[1] != op.result_types)
            throw ParseError(nodes[*signature].begin, "explicit signature mismatch: " + op.name);
    }

    for (std::size_t i = 0; i < op.results.size(); ++i) {
        if (!definitions.emplace(op.results[i], op.result_types[i]).second)
            throw ParseError(op.offset, "duplicate value: " + op.results[i]);
    }
    return op;
}

} // namespace

Module parse(std::string_view source, const mlvm_dialect_registry& registry) {
    static const auto grammar = [] {
        tr_error error = {};
        std::unique_ptr<tr_grammar, decltype(&tr_free)> compiled(tr_compile(grammar_source, &error), tr_free);
        if (!compiled) throw std::runtime_error(error.message);
        return compiled;
    }();
    tr_error error = {};
    std::unique_ptr<tr_document, decltype(&tr_document_free)> document(
        tr_document_parse(grammar.get(), nullptr, source.data(), source.size(), &error), tr_document_free);
    if (!document) throw ParseError(error.offset, error.message);
    const auto* tree = tr_document_tree(document.get());
    const Captures captures{source, tree->nodes};
    Module module;
    std::unordered_map<std::string, std::string> definitions;
    for (std::size_t i = 1; i < tree->count; i = tree->nodes[i].next) {
        if (std::string_view(tree->nodes[i].name) == "operation")
            module.operations.push_back(read_operation(captures, i, registry, definitions));
    }
    return module;
}

} // namespace mlvm::syntax
