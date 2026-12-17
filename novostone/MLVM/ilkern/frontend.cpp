#include "detail.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace mlvm::ilkern::detail {
namespace {

Value rewrite(const mlvm_k_value *term, const mlvm_k_value *rules)
{
    if (term && term->kind == MLVM_K_STRING) {
        const auto *replacement = get(rules, text(term));
        return clone(replacement ? replacement : term);
    }
    if (term && term->kind == MLVM_K_ARRAY) {
        auto value = array();
        for (const auto *child : items(term))
            push(value.get(), rewrite(child, rules));
        return value;
    }
    if (term && term->kind == MLVM_K_OBJECT) {
        auto value = object();
        for (size_t i = 0; i < term->as.object.len; ++i)
            put(value.get(), term->as.object.keys[i], rewrite(term->as.object.values[i], rules));
        const auto *operation = get(value.get(), "op");
        const auto *tag = operation && !text(operation).empty() ? operation : get(value.get(), "kind");
        if (tag && tag->kind == MLVM_K_STRING)
            if (const auto *replacement = get(rules, text(tag)))
                put(value.get(), operation ? "op" : "kind", clone(replacement));
        return value;
    }
    return clone(term);
}

Value normalize_terms(const mlvm_k_value *source)
{
    const auto *spec = get(source, "rules");
    if (!spec)
        spec = get(source, "rewrite_rules");
    auto rules = spec && spec->kind == MLVM_K_OBJECT ? clone(spec) : object();
    if (!spec || spec->kind != MLVM_K_OBJECT)
        for (const auto *rule : items(spec)) {
            const auto *match = get(rule, "match");
            const auto *replacement = get(rule, "replace");
            if (match && match->kind == MLVM_K_STRING && replacement)
                put(rules.get(), text(match), clone(replacement));
        }
    const auto *term = source;
    for (const auto *key : {"term", "ast", "module"})
        if (const auto *field = get(source, key)) {
            term = field;
            break;
        }
    auto value = object();
    put(value.get(), "normalized", rewrite(term, rules.get()));
    put(value.get(), "rule_count", integer(rules->as.object.len));
    put(value.get(), "source_kernel", string("fekern.rewrite.term_rewrite"));
    return value;
}

struct Binding {
    Value definitions = array();
    Value references = array();
};

void walk_bindings(const mlvm_k_value *node, std::map<std::string, Binding> &symbols,
                   mlvm_k_value *references)
{
    if (!node)
        return;
    if (node->kind == MLVM_K_ARRAY) {
        for (const auto *child : items(node))
            walk_bindings(child, symbols, references);
    }
    if (node->kind != MLVM_K_OBJECT)
        return;

    const auto name = text(get(node, "name"));
    if (!name.empty()) {
        const auto kind = text(get(node, "kind"), text(get(node, "type"), "Unknown"));
        std::string lower(kind);
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char ch) { return std::tolower(ch); });
        auto &binding = symbols[std::string(name)];
        auto record = object();
        put(record.get(), "kind", string(kind.empty() ? "Unknown" : kind));
        put(record.get(), "span", clone(get(node, "span")));
        if (lower == "identifier" || lower == "name" || lower == "ref" || lower == "reference") {
            push(binding.references.get(), clone(record.get()));
            put(record.get(), "name", string(name));
            push(references, std::move(record));
        } else {
            push(binding.definitions.get(), std::move(record));
        }
    }
    for (size_t i = 0; i < node->as.object.len; ++i)
        walk_bindings(node->as.object.values[i], symbols, references);
}

Value collect_bindings(const mlvm_k_value *source)
{
    auto references = array();
    auto table = array();
    std::map<std::string, Binding> symbols;
    const auto *ast = get(source, "ast");
    walk_bindings(ast ? ast : source, symbols, references.get());
    for (auto &[name, binding] : symbols) {
        auto entry = object();
        put(entry.get(), "name", string(name));
        put(entry.get(), "definitions", std::move(binding.definitions));
        put(entry.get(), "references", std::move(binding.references));
        push(table.get(), std::move(entry));
    }
    auto value = object();
    put(value.get(), "symbol_table", std::move(table));
    put(value.get(), "references", std::move(references));
    return value;
}

Value summarize(const mlvm_k_value *source, bool lexical)
{
    auto counts = object();
    const auto diagnostics = items(get(source, "diagnostics"));
    const auto records = lexical ? items(get(source, "tokens")) : diagnostics;
    std::map<std::string_view, long long> frequencies;
    for (const auto *record : records)
        ++frequencies[lexical ? text(get(record, "kind"), "UNKNOWN")
                              : text(get(record, "severity"), "error")];
    for (const auto &[key, count] : frequencies)
        put(counts.get(), key, integer(count));
    auto value = object();
    put(value.get(), "diagnostic_count", integer(diagnostics.size()));
    if (lexical) {
        put(value.get(), "token_kinds", std::move(counts));
        put(value.get(), "token_count", integer(records.size()));
    } else {
        put(value.get(), "by_severity", std::move(counts));
        put(value.get(), "valid", boolean(!frequencies.contains("error")));
    }
    return value;
}

Value project_diagnostics(const mlvm_k_value *source)
{
    auto diagnostics = array();
    long long errors = 0;
    for (const auto *item : items(get(source, "diagnostics"))) {
        const auto severity = text(get(item, "severity"), "error");
        auto diagnostic = object();
        put(diagnostic.get(), "severity", string(severity));
        put(diagnostic.get(), "code", string(text(get(item, "code"), "semantic")));
        put(diagnostic.get(), "message", string(text(get(item, "message"), text(item))));
        const auto *path = get(item, "path");
        put(diagnostic.get(), "path", path ? clone(path) : array());
        push(diagnostics.get(), std::move(diagnostic));
        if (severity == "error")
            ++errors;
    }
    auto value = object();
    put(value.get(), "diagnostics", std::move(diagnostics));
    put(value.get(), "error_count", integer(errors));
    return value;
}

} // namespace

Value frontend(std::string_view kernel, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    const auto *source = data(payload);
    if (kernel == "ilkern.frontend.rewrite_import" && operation == "normalize_terms")
        return normalize_terms(source);
    if (kernel == "ilkern.frontend.semantic_import") {
        if (operation == "collect_bindings")
            return collect_bindings(source);
        if (operation == "project_semantic_diagnostics")
            return project_diagnostics(source);
    }
    if (kernel == "ilkern.frontend.validation_import" && operation == "summarize_frontend_validation")
        return summarize(source, false);
    if (kernel == "ilkern.frontend.lexical_import" && operation == "summarize_tokens" &&
        get(source, "tokens"))
        return summarize(source, true);
    return {};
}

} // namespace mlvm::ilkern::detail
