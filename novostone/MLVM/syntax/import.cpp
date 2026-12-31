#include "../ir/compiler_detail.hpp"
#include "../generator/dwarf.hpp"
#include "../generator/gc.hpp"
#include "../generator/sections.hpp"
#include "../generator/trampoline.hpp"
#include "../interop/linking.hpp"
#include "../interop/object.hpp"
#include "../interop/wire.hpp"
#include "../intrinsics/vector.hpp"
#include "lexical_contract.hpp"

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

Value term_rules(const mlvm_k_value *source, bool strict)
{
    const auto *spec = get(source, "rules");
    if (!spec)
        spec = get(source, "rewrite_rules");
    auto rules = spec && spec->kind == MLVM_K_OBJECT ? clone(spec) : object();
    if (spec && spec->kind != MLVM_K_OBJECT) {
        if (strict && spec->kind != MLVM_K_ARRAY)
            throw std::invalid_argument("rewrite rules must be an object or an array");
        for (const auto *rule : items(spec)) {
            const auto *match = get(rule, "match");
            const auto *replacement = get(rule, "replace");
            if (strict && (text(match).empty() || !replacement))
                throw std::invalid_argument("rewrite rule requires a nonempty string match and a replacement");
            if (match && match->kind == MLVM_K_STRING && replacement)
                put(rules.get(), text(match), clone(replacement));
        }
    }
    return rules;
}

Value normalize_terms(const mlvm_k_value *source)
{
    const auto rules = term_rules(source, false);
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

Value names(std::initializer_list<std::string_view> values)
{
    auto result = array();
    for (auto value : values)
        push(result.get(), string(value));
    return result;
}

Value reference(std::string_view name, std::initializer_list<std::string_view> operations)
{
    auto value = object();
    put(value.get(), "name", string(name));
    put(value.get(), "operations", names(operations));
    return value;
}

Value rewrite_frontend(std::string_view op, const mlvm_k_value *source)
{
    if (op == "normalize_terms")
        return normalize_terms(source);
    auto term = reference("fekern.rewrite.term_rewrite",
                          {"match_pattern", "apply_rewrite", "normalize_terms", "reduce_fixpoint"});
    auto system = reference("fekern.rewrite.system", {"validate_rules", "apply_once", "rewrite_fixpoint"});
    auto value = object();
    if (op == "describe_rewrite_frontend") {
        put(value.get(), "term_rewrite", std::move(term));
        put(value.get(), "rewrite_system", std::move(system));
        put(value.get(), "feeds", names({"ilkern.rewrite.egraph_saturation",
                                         "ilkern.dialects.dialect_pattern_rewriter"}));
    } else if (op == "project_rewrite_rules") {
        const auto rules = term_rules(source, true);
        std::map<std::string_view, const mlvm_k_value *> sorted;
        for (size_t i = 0; i < rules->as.object.len; ++i) {
            const std::string_view match = rules->as.object.keys[i];
            if (match.empty())
                throw std::invalid_argument("rewrite rule match cannot be empty");
            sorted.emplace(match, rules->as.object.values[i]);
        }
        auto projected = array();
        for (const auto &[match, replacement] : sorted) {
            auto rule = object();
            put(rule.get(), "match", string(match));
            put(rule.get(), "replace", clone(replacement));
            push(projected.get(), std::move(rule));
        }
        auto references = array();
        push(references.get(), std::move(term));
        push(references.get(), std::move(system));
        put(value.get(), "rules", std::move(projected));
        put(value.get(), "rewrite_kernels", std::move(references));
    } else {
        return {};
    }
    return value;
}

Value describe_semantics()
{
    auto value = object();
    auto kernels = array();
    push(kernels.get(), reference("fekern.semantic.name_resolution", {"resolve_names", "bind_symbols"}));
    push(kernels.get(), reference("fekern.semantic.type_check", {"infer_types", "check_constraints"}));
    push(kernels.get(), reference("fekern.semantic.effect_analysis", {"track_effects", "classify_purity"}));
    push(kernels.get(), reference("fekern.semantic.constant_evaluation", {"fold_constants", "evaluate_expr"}));
    put(value.get(), "semantic_kernels", std::move(kernels));
    put(value.get(), "feeds", names({"ilkern.typed.typed_ir", "ilkern.analysis.dataflow_facts",
                                     "ilkern.lowering.semantic_bridge"}));
    return value;
}

Value describe_validation()
{
    auto value = object();
    auto kernels = array();
    push(kernels.get(), reference("fekern.validation.type_mismatch",
                                  {"check_binop_types", "check_call_args", "check_return_type", "check_assignment"}));
    push(kernels.get(), reference("fekern.validation.pattern_exhaustiveness",
                                  {"collect_variants", "check_coverage", "warn_non_exhaustive", "detect_redundant_arms"}));
    push(kernels.get(), reference("fekern.gate.selection", {"list_gates", "select_gate", "parse_source"}));
    put(value.get(), "validation_kernels", std::move(kernels));
    put(value.get(), "syntax_validator", string("domainlet.fekern.validation.syntactic.SyntacticValidator"));
    put(value.get(), "feeds", names({"ilkern.verify.ir_verifier", "ilkern.frontend.semantic_import"}));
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

std::string_view trim(std::string_view value)
{
    constexpr std::string_view space = " \t\r\n\v\f";
    const auto first = value.find_first_not_of(space);
    if (first == value.npos)
        return {};
    return value.substr(first, value.find_last_not_of(space) - first + 1);
}

std::string_view next_line(std::string_view& source)
{
    const auto newline = source.find('\n');
    const auto count = newline == source.npos ? source.size() : newline + 1;
    const auto line = source.substr(0, count);
    source.remove_prefix(count);
    return line;
}

Value expand_directives(const mlvm_k_value *source, const mlvm_k_value *payload)
{
    const auto *input = get(source, "source");
    if (!input)
        input = get(payload, "source");
    if (!input || input->kind != MLVM_K_STRING)
        throw std::invalid_argument("import_source requires a source string");
    const auto *defines = get(source, "defines");
    if (defines && defines->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("defines must be an object");
    auto symbols = defines ? clone(defines) : object();
    auto remaining = text(input);
    std::string output;
    for (size_t line_number = 1; !remaining.empty(); ++line_number) {
        const auto line = next_line(remaining);
        const auto body = trim(line);
        const auto name = body.substr(0, body.find_first_of(" \t"));
        if (name == ".script" || name == ".lua") {
            const auto start = line_number;
            const auto language = name == ".lua" ? std::string_view("ccamr") : trim(body.substr(name.size()));
            std::string code;
            bool closed = false;
            while (!remaining.empty()) {
                const auto nested = next_line(remaining);
                ++line_number;
                if (trim(nested) == ".end") {
                    closed = true;
                    break;
                }
                code += nested;
            }
            if (!closed)
                throw std::invalid_argument("unterminated script block on line " + std::to_string(start));
            auto request = object();
            put(request.get(), "language", string(language));
            put(request.get(), "code", string(code));
            put(request.get(), "captures", std::move(symbols));
            const auto kernel = name == ".lua" ? "ilkern.metaprog.lua_bridge" : "ilkern.metaprog.script_bridge";
            try {
                auto result = metaprogramming(kernel, "eval_block", request.get(), nullptr);
                symbols = clone(get(result.get(), "symbols"));
                for (const auto *emitted : items(get(result.get(), "emitted"))) {
                    output += text(emitted);
                    output += '\n';
                }
            } catch (const Unavailable &) {
                throw;
            } catch (const std::exception& error) {
                throw std::invalid_argument("script block on line " + std::to_string(start) + ": " + error.what());
            }
            continue;
        }
        if (name == ".end")
            throw std::invalid_argument("unmatched .end on line " + std::to_string(line_number));
        constexpr std::string_view unexpanded[] = {
            ".define", ".equ", ".set", ".undef", ".include", ".incbin", ".incdir",
            ".if", ".ifdef", ".ifndef", ".ifeq", ".ifne", ".elseif", ".else", ".endif",
            ".macro", ".endm", ".invoke", ".repeat", ".endrep", ".while", ".endwhile",
            ".error", ".warning", ".info", ".assert",
        };
        if (std::ranges::find(unexpanded, name) != std::end(unexpanded))
            throw Unavailable("directive " + std::string(name) + " is unavailable on line " +
                              std::to_string(line_number));
        output += line;
    }

    auto result = object();
    put(result.get(), "source", string(output));
    const auto scan = dialects("ilkern.frontend.directive_import", "scan_directives", result.get(), nullptr);
    put(result.get(), "directives", clone(get(scan.get(), "directives")));
    put(result.get(), "symbols", std::move(symbols));
    put(result.get(), "diagnostics", array());
    return result;
}

} // namespace

Value frontend(std::string_view kernel, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    const auto *source = data(payload);
    if (kernel.starts_with("langsys.intrinsics."))
        return intrinsic_kernels::execute(kernel, operation, source);
    if (kernel == "langsys.generator.constant_pool")
        return generator_sections::constant_pool(operation, source);
    if (kernel == "langsys.generator.exception_table")
        return generator_sections::exception_table(operation, source);
    if (kernel == "langsys.generator.trampoline")
        return generator_sections::trampoline(operation, source);
    if (kernel == "langsys.generator.gc_metadata")
        return generator_sections::gc_metadata(operation, source);
    if (kernel == "langsys.generator.debug_info") {
        if (operation == "emit_dwarf_line")
            return generator_sections::dwarf_line(source);
        if (operation == "emit_macro_info")
            return generator_sections::dwarf_macros(source);
        return generator_sections::dwarf_die(operation, source);
    }
    if (kernel == "langsys.interop.module_bridge")
        return interop_kernels::modules(operation, source);
    if (kernel == "langsys.interop.version_handshake")
        return interop_kernels::handshake(operation, source);
    if (kernel == "langsys.interop.ownership_bridge")
        return interop_kernels::ownership(operation, source);
    if (kernel == "langsys.interop.object_protocol")
        return interop_kernels::object_protocol(operation, source);
    if (kernel == "langsys.interop.serialization_bridge")
        return interop_kernels::serialization(operation, source);
    if (kernel == "langsys.interop.ipc_bridge")
        return interop_kernels::ipc(operation, source);
    if (kernel == "langsys.interop.plugin_boundary" && operation == "negotiate_capabilities")
        return interop_kernels::negotiate_plugin(source);
    if (kernel == "ilkern.frontend.directive_import" && operation == "import_source")
        return expand_directives(source, payload);
    if (kernel == "ilkern.frontend.rewrite_import")
        return rewrite_frontend(operation, source);
    if (kernel == "ilkern.frontend.ast_schema_import")
        return frontend_contract::ast_schema(operation, source, payload);
    if (kernel == "ilkern.frontend.semantic_import") {
        if (operation == "collect_bindings")
            return collect_bindings(source);
        if (operation == "project_semantic_diagnostics")
            return project_diagnostics(source);
        if (operation == "describe_semantic_frontend")
            return describe_semantics();
    }
    if (kernel == "ilkern.frontend.validation_import") {
        if (operation == "summarize_frontend_validation")
            return summarize(source, false);
        if (operation == "describe_validation_frontend")
            return describe_validation();
        if (operation == "validate_syntax") {
            const auto ast = frontend_contract::field(source, payload, "ast");
            return frontend_contract::SyntaxValidator{}.validate(ast ? ast : source);
        }
    }
    if (kernel == "ilkern.frontend.lexical_import") {
        if (operation == "describe_lexer") {
            auto value = object();
            put(value.get(), "source_kernel", string("domainlet.fekern.parsing.lexer"));
            put(value.get(), "grammars", names({"default", "c_like", "python_like", "domil"}));
            put(value.get(), "feeds", names({"ilkern.frontend.ast_schema_import", "ilkern.lowering.ast_importer"}));
            return value;
        }
        if (operation == "summarize_tokens" && get(source, "tokens"))
            return summarize(source, true);
        if (operation == "tokenize_source" || operation == "summarize_tokens") {
            auto stream = frontend_contract::lex(source, payload);
            if (operation == "summarize_tokens")
                return summarize(stream.get(), true);
            auto value = object();
            put(value.get(), "token_count", integer(get(stream.get(), "tokens")->as.array.len));
            put(value.get(), "lexical_stream", std::move(stream));
            return value;
        }
    }
    return {};
}

} // namespace mlvm::ilkern::detail
